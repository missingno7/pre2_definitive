/* pre2-ref-trace: the reference tracer (verification/README.md, verification/TRACE.md).
 *
 * Runs the reconstruction's translated game (pre2_recon c/ sources) on its logical machine
 * (native/machine.c) headlessly, drives the front end with timed scan codes, applies a
 * per-gameplay-tick key schedule and state pokes at the head of each tick, and writes one
 * semantic record per gameplay tick (plus records for the nested frames of the death bounce,
 * the exit sequence, the game-over screen and the cave-trigger mini-tick).
 *
 * Hook points (all on the game coroutine, in program order):
 *   __wrap_pre2_view_refresh   MainFrameStep's first call after pre2_frames_run++: tick begin
 *   __wrap_UpdateEffectParticles  step 17: copy of the chain-dot pool before it is freed
 *   __wrap_TryCaveTrigger      step 11: nested-frame context "cave"
 *   __wrap_UpdateLevelState    step 22: "P" record before a sequence, context, level end
 *   __wrap_UpdateCameraShake   step 27: tick end ("T" record)
 *   __wrap_DrawSpriteObjects   nested frames ("N" record after each sprite pass)
 *   __wrap_RunGameOverScreen   nested-frame kind "gameover"
 *   __wrap_RunFrontEnd         front-end exit (level poke of `start poke`), front-end re-entry
 *   __wrap_LoadLevel           level start (segment ordinal)
 *   __wrap_port_in8            the data byte of the synthetic IRQ1 at tick begin
 *   rt_on_service              front-end key script, pause script, phase markers
 *   rt_on_audio_command / rt_on_pcm   audio commands and PCM blocks
 */
#include "ref.h"
#include "c/pre2.h"
#include "c/game.h"
#include "c/level.h"
#include "c/render.h"
#include "c/screens.h"
#include "c/sprites.h"
#include "c/system.h"
#include "c/view.h"
#include "c/vga.h"
#include "c/audio_events.h"
#include "native/machine.h"
#include "native/compositor.h"
#include "native/frame.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ---- configuration ------------------------------------------------------------------------ */
static RefScenario sc;
static RefOut ro;
static int opt_frames, opt_pcm_hash, opt_audio_native, opt_fast_load, opt_fast_vga, opt_vga_check, opt_vga_bus;
static int full_from_seg = -1; static int32_t full_from_tick;
static int dump_seg = -1; static int32_t dump_tick;
static const char *ppm_dir;
static char ppm_ticks[1024];
static FILE *pcm_file;

/* ---- tracer state --------------------------------------------------------------------------- */
static int seg = -1;                 /* level-start ordinal */
static int32_t tick = -1;            /* MainFrameStep index in the segment */
static int32_t total_ticks;
static uint32_t last_frames_run;
static int pending_level_start, gameplay_started, in_tick, stopped;
static int ctx;                      /* 0 main tick, 1 cave mini-tick, 2 UpdateLevelState sequence */
static const char *nested_kind = "";
static int nested_n;
static uint64_t last_tick_ns;
static const char *last_phase;
static char keybuf[64];

/* ---- output helpers ---------------------------------------------------------------------- */
static void level_for_tick(void)
{
    int full = full_from_seg >= 0 && (seg > full_from_seg || (seg == full_from_seg && tick >= full_from_tick));
    ro.level = full ? LEVEL_FULL : ro.level;
}

static const char *tick_key(void)
{
    snprintf(keybuf, sizeof keybuf, "%d:%d", seg, (int)tick);
    return keybuf;
}

static void marker(const char *fmt, ...)
{
    if (stopped) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(ro.f, "L %d:%d %s\n", seg, (int)tick, buf);
}

static void stop(const char *reason)
{
    if (stopped) return;
    marker("end reason=%s ticks=%d", reason, (int)total_ticks);
    stopped = 1;
    rt_request_quit();
}

static void audio_reset(void) { ref_naudio = 0; ref_audio_overflow = 0; }

static int debug_audio = -1;   /* env PRE2_DEBUG_AUDIO: command and block times on stderr */
static void on_audio(uint64_t t, const AudioCmd *c)
{
    if (debug_audio < 0) debug_audio = getenv("PRE2_DEBUG_AUDIO") != 0;
    if (debug_audio) fprintf(stderr, "cmd t=%.3f kind=%d id=%d\n", t / 1e6, c->kind, c->id);
    if (stopped) return;
    if (ref_naudio >= REF_MAX_AUDIO) { ref_audio_overflow++; return; }
    RefAudio *a = &ref_audio[ref_naudio++];
    a->kind = c->kind; a->id = c->id; a->src_kind = (uint8_t)(c->src_kind | (c->src_space ? 0x80 : 0));   /* TRACE.md: bit 7 = screen-local (/screen) */ a->src_ref = c->src_ref; a->x = c->x; a->y = c->y;
}

static uint64_t pcm_blocks;
static void on_pcm(uint64_t t, const uint8_t *pcm, uint32_t n, uint32_t rate)
{
    (void)rate;
    if (debug_audio < 0) debug_audio = getenv("PRE2_DEBUG_AUDIO") != 0;
    if (debug_audio) fprintf(stderr, "blk t=%.3f n=%llu\n", t / 1e6, (unsigned long long)pcm_blocks);
    if (stopped) return;
    if (pcm_file) fwrite(pcm, 1, n, pcm_file);
    if (opt_pcm_hash && gameplay_started)
        fprintf(ro.f, "A %d:%d pcm blk=%llu n=%u hash=%016llX\n", seg, (int)tick, (unsigned long long)pcm_blocks, n,
                (unsigned long long)ref_fnv(pcm, n, REF_FNV0));
    pcm_blocks++;
}

/* ---- frames ------------------------------------------------------------------------------- */
static Pre2Frame frame;

static int ppm_wanted(const char *key)
{
    if (!ppm_dir) return 0;
    char k[112];
    snprintf(k, sizeof k, ",%s,", key);
    char list[1030];
    snprintf(list, sizeof list, ",%s,", ppm_ticks);
    return strstr(list, k) != 0 || !strcmp(ppm_ticks, "all");
}

/* Picture sequence (--pictures, TRACE.md "Picture sequence lines"): at every displayed CRT frame
 * the visible picture as RGB (6-bit DAC entries through the PEL mask, expanded to 8 bits), hashed;
 * a blanked output is the token 0. A V line is written when the hash differs from the last one. */
static int opt_pictures;
static int opt_empty_above_map;
static Pre2Frame vframe;
static uint64_t last_vhash = 1;
static uint32_t vcount;
static uint64_t picture_hash(const Pre2Frame *f)
{
    if (f->blank) return 0;
    uint64_t h = REF_FNV0;
    for (size_t i = 0; i < (size_t)f->w * f->h; i++) {
        const uint8_t *c = f->palette[f->index[i] & f->pel_mask];
        uint8_t rgb[3] = { (uint8_t)(c[0] << 2 | c[0] >> 4), (uint8_t)(c[1] << 2 | c[1] >> 4), (uint8_t)(c[2] << 2 | c[2] >> 4) };
        h = ref_fnv(rgb, 3, h);
    }
    return h;
}

static void on_display_frame(uint64_t t, uint16_t start)
{
    if (stopped || !opt_pictures) return;
    compositor_publish(t, start, &vframe);
    uint64_t h = picture_hash(&vframe);
    if (h == last_vhash) return;
    last_vhash = h;
    if (opt_vga_check) {
        uint32_t first = 0, n = compositor_diff_vga(&first);
        if (n) fprintf(ro.f, "# vga-diff V%u n=%u first=%05X\n", (unsigned)vcount, (unsigned)n, (unsigned)first);
    }
    fprintf(ro.f, "V %d:%d pic n=%u hash=%016llX in=%d t=%.1f phase=%s start=%04X pel=%d\n", seg, (int)tick, (unsigned)vcount++,
            (unsigned long long)h, in_tick, t / 1e6, pre2_phase, start, pre2_vga.attr[0x13] & 7);
    if (ppm_dir && !strcmp(ppm_ticks, "pictures")) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s_v%05u.ppm", ppm_dir, sc.name, (unsigned)(vcount - 1));
        FILE *p = fopen(path, "wb");
        if (p) {
            fprintf(p, "P6\n%u %u\n255\n", vframe.w, vframe.h);
            for (size_t i = 0; i < (size_t)vframe.w * vframe.h; i++) {
                const uint8_t *c = vframe.palette[vframe.index[i] & vframe.pel_mask];
                uint8_t rgb[3] = { (uint8_t)(c[0] << 2 | c[0] >> 4), (uint8_t)(c[1] << 2 | c[1] >> 4), (uint8_t)(c[2] << 2 | c[2] >> 4) };
                if (vframe.blank) rgb[0] = rgb[1] = rgb[2] = 0;
                fwrite(rgb, 1, 3, p);
            }
            fclose(p);
        }
    }
}

/* The F line of a record (T at tick end, N after a nested sprite pass). */
static void frame_record(const char *key)
{
    if (!opt_frames) return;
    uint16_t start = (uint16_t)(pre2_vga.crtc[0x0C] << 8 | pre2_vga.crtc[0x0D]);
    compositor_publish(rt_now(), start, &frame);
    uint64_t h = ref_fnv(frame.index, (size_t)frame.w * frame.h, REF_FNV0);
    h = ref_fnv(frame.palette, sizeof frame.palette, h);
    fprintf(ro.f, "F %s frame w=%u h=%u blank=%u hash=%016llX\n", key, frame.w, frame.h, frame.blank, (unsigned long long)h);
    if (opt_vga_check) {
        /* the compositor's store against the VGA model's planes (the pixels the real blitters wrote) */
        uint32_t first = 0, n = compositor_diff_vga(&first);
        if (n) fprintf(ro.f, "# vga-diff %s n=%u first=%05X\n", key, (unsigned)n, (unsigned)first);
    }
    if (ppm_wanted(key)) {
        char path[1024], name[112];
        snprintf(name, sizeof name, "%s", key);
        for (char *c = name; *c; c++) if (*c == ':' || *c == '/') *c = '_';
        snprintf(path, sizeof path, "%s/%s_%s.ppm", ppm_dir, sc.name, name);
        FILE *p = fopen(path, "wb");
        if (p) {
            fprintf(p, "P6\n%u %u\n255\n", frame.w, frame.h);
            for (size_t i = 0; i < (size_t)frame.w * frame.h; i++) {
                const uint8_t *c = frame.palette[frame.index[i]];
                uint8_t rgb[3] = { (uint8_t)(c[0] << 2 | c[0] >> 4), (uint8_t)(c[1] << 2 | c[1] >> 4), (uint8_t)(c[2] << 2 | c[2] >> 4) };
                fwrite(rgb, 1, 3, p);
            }
            fclose(p);
        }
    }
}

static void record(char tag, const char *key, int nested)
{
    int saved = ro.level;
    level_for_tick();
    ref_dump_record(&ro, tag, key, nested);
    ro.level = saved;
    audio_reset();
}

/* ---- synthetic IRQ1 (tick-begin key application) ----------------------------------------- */
static int inject_active;
static uint8_t inject_byte;
uint8_t __real_port_in8(uint16_t port);
uint8_t __wrap_port_in8(uint16_t port)
{
    if (inject_active && port == 0x60) return inject_byte;
    return __real_port_in8(port);
}

/* KeyboardIsr with this byte on port 60h: exactly what one IRQ1 does (LastScanCode, F3 toggle,
 * KeyDownTable). Called at tick begin, where no service point lies between it and the previous
 * tick's last one, so it is the state an IRQ1 delivered at that last service point leaves. */
static void irq1(uint8_t code)
{
    inject_active = 1; inject_byte = code;
    (void)KeyboardIsr();
    inject_active = 0;
}

/* ---- pause script (service points inside a tick whose schedule holds P) --------------------- */
static int pause_stage;
static uint64_t pause_t;

static void pause_service(uint64_t now)
{
    if (!pause_stage || !in_tick || ctx) return;
    if (pause_stage == 1) { rt_key_at(0x99, now); pause_stage = 2; pause_t = now; }
    else if (pause_stage == 2 && now - pause_t >= (uint64_t)sc.pause_ms * 1000000ull) { rt_key_at(0x19, now); pause_stage = 3; pause_t = now; }
    else if (pause_stage == 3 && now - pause_t >= 100000000ull) { rt_key_at(0x99, now); pause_stage = 0; }
}

/* ---- tick begin / end ------------------------------------------------------------------- */
static void apply_pokes(void)
{
    for (int i = 0; i < sc.npokes; i++) {
        const RefPoke *p = &sc.pokes[i];
        if (p->seg != seg || p->tick != tick) continue;
        const RefLabel *l = ref_label_find(p->label);
        if (!l) { fprintf(stderr, "poke: unknown label %s\n", p->label); exit(2); }
        int w = p->width ? p->width : (ref_label_width(l) ? ref_label_width(l) : 1);
        for (int k = 0; k < w; k++) SET_DB((uint16_t)(l->off + k), (uint8_t)(p->value >> (8 * k)));
        marker("poke %s=%0*X", p->label, 2 * w, (unsigned)p->value);
    }
}

/* --empty-above-map: the map cells of the 32 rows above row 0 read 0 while creatures, particles,
 * projectiles and the player probe the map. Their 16-bit offsets wrap to the end of the level
 * segment, past the decoded files. There lie the saved rows of the rising blocks, the tail of the
 * compressed backdrop, and behind it whatever was loaded around it (the music module of the level
 * when a Sound Blaster is present, MAP.SQZ, ...): they are put back after the routine. The native
 * engine keeps those cells empty (docs/DEVIATIONS.md, "Cells above the map"); with this option the
 * rest of the game can still be compared after such a probe. */
static uint8_t above_saved[0x2000];
static uint32_t above_from, above_at;

static void above_map_clear(void)
{
    if (!opt_empty_above_map) return;
    above_from = DB(DS_MapRows) * 256u + 32000u;
    if (above_from < 0xE000u) above_from = 0xE000u;
    if (above_from >= 0x10000u) return;
    above_at = lin(DW(DS_LevelSegment), 0) + above_from;
    memcpy(above_saved, pre2_mem + above_at, 0x10000u - above_from);
    memset(pre2_mem + above_at, 0, 0x10000u - above_from);
}
static void above_map_restore(void)
{
    if (opt_empty_above_map && above_from < 0x10000u) memcpy(pre2_mem + above_at, above_saved, 0x10000u - above_from);
}
#define ABOVE_MAP_WRAP(ret, name, params, args) \
    ret __real_##name params; \
    ret __wrap_##name params { above_map_clear(); ret r = __real_##name args; above_map_restore(); return r; }
#define ABOVE_MAP_WRAP_VOID(name) \
    void __real_##name(void); \
    void __wrap_##name(void) { above_map_clear(); __real_##name(); above_map_restore(); }
ABOVE_MAP_WRAP(int, UpdateObjects, (void), ())
ABOVE_MAP_WRAP(int, UpdatePlayerProjectiles, (void), ())
ABOVE_MAP_WRAP(int, UpdatePlayer, (uint16_t cx), (cx))
ABOVE_MAP_WRAP_VOID(UpdateBurstParticles)

static void tick_begin(void)
{
    if (pending_level_start) {
        pending_level_start = 0;
        seg++; tick = -1;
        if (sc.max_segments && seg >= sc.max_segments) { stop("max-segments"); return; }
        marker("levelstart CurrentLevel=%02X ExpertMode=%02X DemoPlayback=%02X Lives=%02X ScoreHigh=%04X ScoreLow=%04X",
               DB(DS_CurrentLevel), DB(DS_ExpertMode), DB(DS_DemoPlayback), DB(DS_Lives), DW(DS_ScoreHigh), DW(DS_ScoreLow));
    }
    if (sc.max_ticks && total_ticks >= sc.max_ticks) { stop("max-ticks"); return; }
    tick++; total_ticks++;
    last_tick_ns = rt_now();
    apply_pokes();
    ref_slow_begin = DW(DS_SlowTickCount);
    /* the scheduled key set: releases first, then presses, each in scan-code order */
    uint8_t want[128];
    if (DB(DS_DemoPlayback)) memset(want, 0, sizeof want);
    else ref_scenario_keys(&sc, seg, tick, want);
    /* start keys: the schedule manages only the codes its hold rules name (the timed key events
     * own the rest) */
    for (int c = 2; c < 128; c++) if (!want[c] && DB((uint16_t)(DS_KeyDownTable + c)) && ref_scenario_manages(&sc, c)) irq1((uint8_t)(c | 0x80));
    for (int c = 2; c < 128; c++) if (want[c] && !DB((uint16_t)(DS_KeyDownTable + c))) irq1((uint8_t)c);
    memcpy(ref_held, want, sizeof want);
    if (want[0x19]) pause_stage = 1;
    in_tick = 1; ctx = 0; ref_dots_valid = 0;
}

static void tick_end(void)
{
    record('T', tick_key(), 0);
    frame_record(tick_key());
    if (dump_seg == seg && dump_tick == tick) ref_dump_everything(&ro, 'D', tick_key());
    in_tick = 0;
}

/* ---- wrapped calls ------------------------------------------------------------------------ */
void __real_pre2_view_refresh(void);
void __wrap_pre2_view_refresh(void)
{
    if (!stopped && pre2_frames_run != last_frames_run) {
        last_frames_run = pre2_frames_run;
        tick_begin();
    }
    __real_pre2_view_refresh();
}

void __real_UpdateEffectParticles(void);
void __wrap_UpdateEffectParticles(void)
{
    if (in_tick && ctx == 0) { memcpy(ref_dots, pre2_mem + lin(DATA_SEG, DS_DebrisRecord), sizeof ref_dots); ref_dots_valid = 1; }
    __real_UpdateEffectParticles();
}

void __real_TryCaveTrigger(void);
void __wrap_TryCaveTrigger(void)
{
    int saved = ctx;
    if (in_tick) { ctx = 1; nested_kind = "cave"; nested_n = 0; }
    __real_TryCaveTrigger();
    ctx = saved;
}

void __real_DrawSpriteObjects(void);
void __wrap_DrawSpriteObjects(void)
{
    __real_DrawSpriteObjects();
    if (stopped || !in_tick || ctx == 0) return;
    char k[96];
    snprintf(k, sizeof k, "%d:%d/%s:%d", seg, (int)tick, nested_kind, nested_n++);
    record('N', k, 1);
    frame_record(k);
}

void __real_RunGameOverScreen(void);
void __wrap_RunGameOverScreen(void)
{
    const char *saved = nested_kind;
    int saved_n = nested_n;
    if (in_tick) { nested_kind = "gameover"; nested_n = 0; }
    __real_RunGameOverScreen();
    nested_kind = saved; nested_n = saved_n;
}

int __real_UpdateLevelState(uint16_t *ax);
int __wrap_UpdateLevelState(uint16_t *ax)
{
    if (stopped || !in_tick) return __real_UpdateLevelState(ax);
    /* the path UpdateLevelState will take (its priority order, level-progression.md 2) */
    uint8_t mode = DB(DS_LevelEndMode), rs = DB(DS_RespawnState), es = DB(DS_EndSignal);
    const char *kind = mode == 1 ? "exit" : mode >= 2 ? (DB(DS_CurrentLevel) < 0x0A ? "warp" : "warpreturn")
                     : rs == 1 ? "respawn" : es == 1 ? "lifelost" : es == 0xFF ? "ending" : 0;
    if (kind) {
        marker("sequence kind=%s", kind);
        record('P', tick_key(), 0);
    }
    ctx = 2; nested_kind = mode ? "exit" : "bounce"; nested_n = 0;
    int r = __real_UpdateLevelState(ax);
    ctx = 0;
    if (stopped) return r;
    if (r == 1) {
        marker("levelend ax=%04X CurrentLevel=%02X Lives=%02X ScoreHigh=%04X ScoreLow=%04X", *ax, DB(DS_CurrentLevel),
               DB(DS_Lives), DW(DS_ScoreHigh), DW(DS_ScoreLow));
        record('T', tick_key(), 0);
        in_tick = 0;
    } else if (kind) marker("respawn");
    return r;
}

void __real_UpdateCameraShake(void);
void __wrap_UpdateCameraShake(void)
{
    __real_UpdateCameraShake();
    if (!stopped && in_tick) tick_end();
}

int __real_LoadLevel(uint16_t ax);
int __wrap_LoadLevel(uint16_t ax)
{
    if (!stopped) { pending_level_start = 1; gameplay_started = 1; }
    return __real_LoadLevel(ax);
}

/* ---- front end -------------------------------------------------------------------------- */
enum { FE_BOOT, FE_MENU, FE_SCREEN_WAIT, FE_MODE, FE_CODE, FE_DEMO, FE_DONE, FE_KEYS };
static int fe = FE_BOOT, fe_target, fe_typed;
static uint64_t fe_t, fe_busy, fe_last_tap, fe_last_assist;
static uint8_t fe_wave;
static char fe_code[5];

/* Level codes for the canonical machine profile (BIOS fold 0 -> seed 0020h, CpuClass 3;
 * passwords.md section 3). Expert stage 9 (B005) is not accepted by the game. */
static const char *const codes[2][10] = {
    { "A305", "A205", "A105", "A005", "A705", "A605", "A505", "A405", "AB05", "AA05" },
    { "A905", "A805", "AF05", "AE05", "AD05", "AC05", "B305", "B205", "B105", "B005" },
};
static uint8_t code_scan(char c)
{
    static const char *digits = "1234567890";
    const char *d = strchr(digits, c);
    if (d) return (uint8_t)(0x02 + (d - digits));
    switch (c) { case 'A': return 0x1E; case 'B': return 0x30; case 'C': return 0x2E; case 'D': return 0x20; case 'E': return 0x12; case 'F': return 0x21; }
    return 0;
}

static void tap(uint8_t code, uint64_t now, uint64_t busy_ns)
{
    rt_key_at(code, now);
    rt_key_at((uint8_t)(code | 0x80), now + 100000000ull);
    fe_busy = now + busy_ns;
}

static void front_end_service(uint64_t now)
{
    const char *ph = pre2_phase;
    static int last_fe = -1;
    static int debug = -1;
    if (debug < 0) debug = getenv("REF_DEBUG") != 0;
    if (debug && fe != last_fe) {
        fprintf(stderr, "fe %d at %.3f s phase %s FrameCallback %04X WavePhase %02X\n", fe, now / 1e9, ph, DW(DS_FrameCallback), DB(DS_WavePhase));
        last_fe = fe;
    }
    switch (fe) {
    case FE_BOOT:
        if (!strcmp(ph, "RunFrontEnd()")) { fe = FE_MENU; fe_t = now; break; }
        if (now - fe_last_tap >= 1200000000ull || !fe_last_tap) { tap(0x1C, now, 0); fe_last_tap = now; }
        break;
    case FE_MENU:
        if (now - fe_t < 1000000000ull) break;
        if (sc.start == START_DEMO) { fe = FE_DEMO; break; }
        fe_wave = DB(DS_WavePhase);
        if (sc.start == START_CODE) {
            snprintf(fe_code, sizeof fe_code, "%s", codes[sc.expert][sc.level]);
            fe_target = CS_UpdateCodeEntryFrame; fe_typed = 0; tap(0x03, now, 300000000ull);
        } else { fe_target = CS_UpdateModeSelectFrame; tap(0x02, now, 300000000ull); }
        fe = FE_SCREEN_WAIT;
        break;
    case FE_SCREEN_WAIT:
        if (now < fe_busy) break;
        if (DW(DS_FrameCallback) == fe_target && DB(DS_WavePhase) != fe_wave)
            fe = fe_target == CS_UpdateCodeEntryFrame ? FE_CODE : FE_MODE;
        break;
    case FE_MODE:
        if (now < fe_busy) break;
        if (DB(DS_ExpertFlag) != (uint8_t)sc.expert) tap(0x4D, now, 400000000ull);
        else { tap(0x1C, now, 0); fe = FE_DONE; }
        break;
    case FE_CODE:
        if (now < fe_busy) break;
        /* A rejected entry (e.g. the '2' that opened the screen typed as a first digit when it
         * was still the last scan code at the screen's first frame, passwords.md 5): wait for the
         * 140-frame error display to clear the boxes, then type the code again. */
        if (DB(DS_CodeEntryState) == 1) {
            static int retries;
            if (fe_typed) { fe_typed = 0; if (++retries > 3) { stop("code-rejected"); break; } }
            break;
        }
        if (DW(DS_CodeInputCount) != (uint16_t)fe_typed) {
            if (DW(DS_CodeInputCount) > (uint16_t)fe_typed && DW(DS_CodeInputCount) < 4) tap(0x0B, now, 300000000ull);  /* fill */
            break;
        }
        if (fe_typed < 4) {
            tap(code_scan(fe_code[fe_typed]), now, 300000000ull);
            fe_typed++;                     /* FE_DONE when RunFrontEnd returns */
        }
        break;
    default:
        break;
    }
}

/* After the front end: a RETURN tap every 1.2 s when no gameplay tick has begun for 3 s and
 * no map is scrolling in (castle picture, game-over screen, ending picture). Never in a demo. */
static void assist_service(uint64_t now)
{
    if (fe != FE_DONE || DB(DS_DemoPlayback) || !strcmp(pre2_phase, "ShowWorldMapScrollIn()")) return;
    if (!last_tick_ns || now - last_tick_ns < 3000000000ull || now - fe_last_assist < 1200000000ull) return;
    tap(0x1C, now, 0);
    fe_last_assist = now;
}

/* start keys: the scenario's timed key events, queued one second ahead of their time (the
 * machine's key queue is a time-ordered FIFO; queuing late keeps the pause script's taps in order). */
static int timed_next;
static void timed_service(uint64_t now)
{
    while (timed_next < sc.ntimed && sc.timed[timed_next].at_ms * 1000000ull <= now + 1000000000ull) {
        const RefTimedKey *k = &sc.timed[timed_next++];
        uint64_t at = k->at_ms * 1000000ull;
        rt_key_at((uint8_t)(k->code | (k->down ? 0 : 0x80)), at > now ? at : now);
    }
}

static void service(void)
{
    if (stopped) return;
    uint64_t now = rt_now();
    timed_service(now);
    if (last_phase != pre2_phase && (!last_phase || strcmp(last_phase, pre2_phase))) {
        marker("phase %s", pre2_phase);
    }
    last_phase = pre2_phase;
    front_end_service(now);
    assist_service(now);
    pause_service(now);
}

int __real_RunFrontEnd(void);
int __wrap_RunFrontEnd(void)
{
    if (!stopped && gameplay_started && sc.stop_at_frontend) stop("frontend");
    int r = __real_RunFrontEnd();
    if (stopped) return r;
    if (r == 0 && sc.start == START_POKE && !gameplay_started) {
        SET_DB(DS_CurrentLevel, (uint8_t)sc.level);
        SET_DB(DS_ExpertMode, (uint8_t)sc.expert);
        marker("frontend-poke CurrentLevel=%02X ExpertMode=%02X", sc.level, sc.expert);
    }
    marker("frontend-exit CurrentLevel=%02X ExpertMode=%02X DemoPlayback=%02X", DB(DS_CurrentLevel), DB(DS_ExpertMode), DB(DS_DemoPlayback));
    if (fe != FE_DONE && fe != FE_DEMO && fe != FE_CODE && fe != FE_KEYS) fprintf(stderr, "pre2-ref-trace: front end left in driver state %d\n", fe);
    fe = sc.start == START_DEMO ? FE_DEMO : sc.start == START_KEYS ? FE_KEYS : FE_DONE;
    audio_reset();                          /* tick 0 carries the commands from here on (map, level start) */
    return r;
}

/* ---- main ------------------------------------------------------------------------------- */
static void usage(void)
{
    fprintf(stderr,
        "usage: pre2-ref-trace --assets DIR --scenario FILE [--out FILE]\n"
        "         [--trace-level brief|full] [--nested-full] [--full-from SEG:TICK] [--dump-tick SEG:TICK]\n"
        "         [--frames] [--ppm-dir DIR --ppm-ticks SEG:TICK,...|all] [--pcm FILE] [--pcm-hash]\n"
        "         [--audio sb|native] [--fast-load] [--fast-vga] [--vga-bus] [--vga-check] [--pictures] [--empty-above-map]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *assets = 0, *scenario = 0, *outpath = 0, *pcm = 0;
    ro.level = LEVEL_BRIEF;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = i + 1 < argc ? argv[i + 1] : 0;
        if (!strcmp(a, "--assets") && v) { assets = v; i++; }
        else if (!strcmp(a, "--scenario") && v) { scenario = v; i++; }
        else if (!strcmp(a, "--out") && v) { outpath = v; i++; }
        else if (!strcmp(a, "--trace-level") && v) { ro.level = !strcmp(v, "full") ? LEVEL_FULL : LEVEL_BRIEF; i++; }
        else if (!strcmp(a, "--nested-full")) ro.nested_full = 1;
        else if (!strcmp(a, "--full-from") && v) { if (sscanf(v, "%d:%d", &full_from_seg, &full_from_tick) != 2) usage(); i++; }
        else if (!strcmp(a, "--dump-tick") && v) { if (sscanf(v, "%d:%d", &dump_seg, &dump_tick) != 2) usage(); i++; }
        else if (!strcmp(a, "--frames")) opt_frames = 1;
        else if (!strcmp(a, "--ppm-dir") && v) { ppm_dir = v; opt_frames = 1; i++; }
        else if (!strcmp(a, "--ppm-ticks") && v) { snprintf(ppm_ticks, sizeof ppm_ticks, "%s", v); i++; }
        else if (!strcmp(a, "--pcm") && v) { pcm = v; i++; }
        else if (!strcmp(a, "--pcm-hash")) opt_pcm_hash = 1;
        else if (!strcmp(a, "--audio") && v) { opt_audio_native = !strcmp(v, "native"); i++; }
        else if (!strcmp(a, "--fast-load")) opt_fast_load = 1;
        else if (!strcmp(a, "--fast-vga")) opt_fast_vga = 1;
        else if (!strcmp(a, "--vga-bus")) opt_vga_bus = 1;
        else if (!strcmp(a, "--vga-check")) { opt_vga_check = 1; opt_frames = 1; }
        else if (!strcmp(a, "--empty-above-map")) opt_empty_above_map = 1;
        else if (!strcmp(a, "--pictures")) { opt_pictures = 1; opt_frames = 1; }
        else usage();
    }
    if (!assets || !scenario) usage();
    ref_labels_init();
    if (ref_scenario_load(&sc, scenario)) return 2;
    if (sc.timing_fast) { opt_fast_load = 1; opt_fast_vga = 1; }   /* timing fast: the native clock */
    /* --vga-bus: VGA bus time stays charged. A zero-cost machine runs several frames of a
     * WaitVerticalRetraceStart loop (MODE / ENTER CODE) inside one retrace; with bus time the
     * frame code outlasts the retrace, as on the machines the game was written for. */
    if (opt_vga_bus) opt_fast_vga = 0;
    ro.f = outpath ? fopen(outpath, "w") : stdout;
    if (!ro.f) { fprintf(stderr, "cannot write %s\n", outpath); return 2; }
    if (pcm && !(pcm_file = fopen(pcm, "wb"))) { fprintf(stderr, "cannot write %s\n", pcm); return 2; }

    fprintf(ro.f, "# pre2-ref-trace 1\n# scenario %s\n", sc.name);
    fprintf(ro.f, "# reference date=%04d-%02d-%02d cpu=386(class3) bios-fold=0 sound=sb:220h/irq7 audio=%s load=%s vga-bus=%s%s\n",
            sc.year, sc.month, sc.day, opt_audio_native ? "native" : "sb", opt_fast_load ? "instant" : "period",
            opt_fast_vga ? "free" : "period", opt_empty_above_map ? " above-map=empty" : "");
    fprintf(ro.f, "# level=%s nested=%s full-from=", ro.level == LEVEL_FULL ? "full" : "brief", ro.nested_full ? "full" : "brief");
    if (full_from_seg >= 0) fprintf(ro.f, "%d:%d\n", full_from_seg, (int)full_from_tick);
    else fprintf(ro.f, "-\n");

    if (sc.start == START_KEYS) fe = FE_KEYS;   /* no driver: the scenario's key events only */
    rt_boot(assets, sc.year, sc.month, sc.day);
    vga_memory_off = !opt_vga_check;        /* production: video memory not modelled (nullvga.c: same game);
                                               --vga-check models it to check the compositor */
    if (opt_frames) compositor_init();      /* presentation only (present_purity.c) */
    RtConfig cfg = { 0 };
    cfg.fast_load = opt_fast_load; cfg.fast_vga = opt_fast_vga; cfg.audio_native = opt_audio_native;
    rt_on_service = service;
    rt_on_audio_command = on_audio;
    rt_on_pcm = on_pcm;
    rt_on_display_frame = on_display_frame;
    if (rt_init(&cfg)) { fprintf(stderr, "rt_init failed\n"); return 1; }

    uint64_t limit = (uint64_t)(sc.max_seconds * 1e9), t = 0;
    RtStatus st = RT_STEP_DONE;
    while (!stopped && t < limit) {
        t += RT_NS_PER_SEC / 20;
        st = rt_run_until(t);
        if (st != RT_STEP_DONE) break;
    }
    if (!stopped) {
        fprintf(ro.f, "L %d:%d end reason=%s ticks=%d\n", seg, (int)tick,
                st == RT_EXITED ? "exited" : st == RT_QUIT ? "quit" : "time-limit", (int)total_ticks);
    }
    const RtStats *s = rt_stats();
    fprintf(stderr, "%s: %d ticks in %d segments, %.2f s logical, %llu timer ticks, %llu audio blocks\n",
            sc.name, (int)total_ticks, seg + 1, rt_now() / 1e9, (unsigned long long)s->ticks, (unsigned long long)s->audio_blocks);
    if (pcm_file) fclose(pcm_file);
    if (ro.f != stdout) fclose(ro.f);
    return 0;
}
