/* The semantic trace format (verification/TRACE.md): sections, field order, symbolic pointers,
 * group hashes. Everything is read from the reference's memory model at the hook point and
 * written as names and values; no address appears in the output. */
#include "ref.h"
#include "c/pre2.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "labels_gen.h"

RefAudio ref_audio[REF_MAX_AUDIO];
int ref_naudio, ref_audio_overflow;
uint8_t ref_dots[20 * 6];
int ref_dots_valid;
uint8_t ref_held[128];
uint16_t ref_slow_begin;

/* ---- regions that have no DATA label (RECORDS.INC, game-state.md section 5) -------------- */
#define ENTITY_ARENA   0x8489u     /* EntityArena: 2048 bytes, variable stride */
#define ENTITY_ARENA_N 0x0800u
#define CAVE_TRIGGERS  0x8367u     /* 20 x 7 */
#define PROX_TRIGGERS  0x83F3u     /* 15 x 0Ah */
#define SECRET_CELLS   0x8C8Du     /* 80 x 5 */
#define EFFECT_SOURCES 0x8F1Du     /* 70 x 7 */
#define TERRAIN        0x9107u     /* 16 x 0Fh */
#define FIREFLIES      0x6EA9u     /* 20 x 8 (inside FlakeTable's extent) */
#define FLAKE_BYTES    0x200u      /* FlakeTable: 256 words */

uint64_t ref_fnv(const void *p, size_t n, uint64_t h)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}

/* ---- labels ------------------------------------------------------------------------------ */
#define NLABELS (sizeof ref_ds_labels / sizeof ref_ds_labels[0])
static RefLabel labels[NLABELS];          /* sorted by offset, then name */
static size_t nlabels;

static int width_of_type(const char *t) { return !strcmp(t, "byte") ? 1 : !strcmp(t, "word") ? 2 : 4; }

static int by_off(const void *a, const void *b)
{
    const RefLabel *x = a, *y = b;
    if (x->off != y->off) return x->off < y->off ? -1 : 1;
    return strcmp(x->name, y->name);
}

void ref_labels_init(void)
{
    for (size_t i = 0; i < NLABELS; i++) {
        labels[i] = ref_ds_labels[i];
        for (size_t k = 0; k < sizeof ref_asm_types / sizeof ref_asm_types[0]; k++)
            if (!strcmp(ref_asm_types[k].name, labels[i].name)) { labels[i].width = (uint8_t)width_of_type(ref_asm_types[k].type); break; }
        /* declared `label byte` but incremented as a word (INC WORD, game-loop.md 4.2) */
        if (!strcmp(labels[i].name, "SpritePassCounter")) labels[i].width = 2;
    }
    nlabels = NLABELS;
    qsort(labels, nlabels, sizeof labels[0], by_off);
}

const RefLabel *ref_label_find(const char *name)
{
    for (size_t i = 0; i < nlabels; i++) if (!strcmp(labels[i].name, name)) return &labels[i];
    return 0;
}

int ref_label_width(const RefLabel *l) { return l->width; }

static const RefLabel *need(const char *name)
{
    const RefLabel *l = ref_label_find(name);
    if (!l) { fprintf(stderr, "pre2-ref-trace: DATA label %s not found in the recon symbol table\n", name); exit(2); }
    return l;
}

/* ---- symbolic pointers (TRACE.md "Pointers") ---------------------------------------------- */
static void sym(uint16_t p, char *out, size_t n)
{
    if (p == 0xFFFF) { snprintf(out, n, "none"); return; }
    if (p >= ENTITY_ARENA && p < ENTITY_ARENA + ENTITY_ARENA_N) {
        uint16_t a = ENTITY_ARENA;
        for (int i = 0; ; i++) {
            uint8_t stride = DB(a);
            if (stride >= 0x32 || stride == 0) break;
            if (p >= a && p < a + stride) {
                if (p == a) snprintf(out, n, "E%d", i); else snprintf(out, n, "E%d+%X", i, (unsigned)(p - a));
                return;
            }
            a = (uint16_t)(a + stride);
            if (a >= ENTITY_ARENA + ENTITY_ARENA_N) break;
        }
        snprintf(out, n, "EntityArena+%X", (unsigned)(p - ENTITY_ARENA));
        return;
    }
    static const struct { const char *name; uint16_t base, size, count; } arrays[] = {
        { "S", DS_RenderSlots, 0x12, 116 }, { "Src", EFFECT_SOURCES, 7, 70 }, { "Cell", SECRET_CELLS, 5, 80 },
        { "Terr", TERRAIN, 0x0F, 16 }, { "Cave", CAVE_TRIGGERS, 7, 20 }, { "Prox", PROX_TRIGGERS, 0x0A, 15 },
        { "L5P", DS_L5Projectile, 0x0B, 5 }, { "Dot", DS_DebrisRecord, 6, 20 }, { "Ffly", FIREFLIES, 8, 20 },
    };
    for (size_t k = 0; k < sizeof arrays / sizeof arrays[0]; k++) {
        uint32_t end = (uint32_t)arrays[k].base + (uint32_t)arrays[k].size * arrays[k].count;
        if (p >= arrays[k].base && p < end) {
            unsigned i = (p - arrays[k].base) / arrays[k].size, f = (p - arrays[k].base) % arrays[k].size;
            if (f) snprintf(out, n, "%s%u+%X", arrays[k].name, i, f); else snprintf(out, n, "%s%u", arrays[k].name, i);
            return;
        }
    }
    /* nearest DATA label at or below */
    const RefLabel *best = 0;
    for (size_t i = 0; i < nlabels && labels[i].off <= p; i++) best = &labels[i];
    if (!best || p == 0) { snprintf(out, n, "%X", (unsigned)p); return; }
    if (best->off == p) snprintf(out, n, "%s", best->name);
    else snprintf(out, n, "%s+%X", best->name, (unsigned)(p - best->off));
}

/* ---- line assembly ------------------------------------------------------------------------ */
static RefOut *out;
static char tag;
static const char *key;
static int printing;            /* print the lines of the current group (else only hash them) */
static uint64_t group_hash;
static char body[16384];
static size_t blen;

static void line_begin(const char *section, int index)
{
    if (index >= 0) blen = (size_t)snprintf(body, sizeof body, "%s#%d", section, index);
    else blen = (size_t)snprintf(body, sizeof body, "%s", section);
}
static void addf(const char *fmt, ...)
{
    if (blen >= sizeof body - 1) return;
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(body + blen, sizeof body - blen, fmt, ap);
    va_end(ap);
    if (k > 0) blen += (size_t)k;
    if (blen > sizeof body - 1) blen = sizeof body - 1;
}
static void line_end(void)
{
    group_hash = ref_fnv(body, blen, group_hash);
    group_hash = ref_fnv("\n", 1, group_hash);
    if (printing) fprintf(out->f, "%c %s %s\n", tag, key, body);
}

static void f8(const char *n, uint8_t v) { addf(" %s=%02X", n, v); }
static void f16(const char *n, uint16_t v) { addf(" %s=%04X", n, v); }
static void fptr(const char *n, uint16_t v) { char s[64]; sym(v, s, sizeof s); addf(" %s=%s", n, s); }
static void fhex(const char *n, uint16_t off, unsigned count)
{
    addf(" %s=", n);
    for (unsigned i = 0; i < count; i++) addf("%02X", DB((uint16_t)(off + i)));
}

/* A labelled field: name ['*' prefix = symbolic pointer], declared width. */
static void flabel(const char *spec)
{
    int pointer = spec[0] == '*';
    const RefLabel *l = need(pointer ? spec + 1 : spec);
    if (pointer) { fptr(l->name, DW(l->off)); return; }
    switch (l->width) {
    case 1: f8(l->name, DB(l->off)); break;
    case 2: f16(l->name, DW(l->off)); break;
    default: addf(" %s=%04X%04X", l->name, DW((uint16_t)(l->off + 2)), DW(l->off)); break;
    }
}
static void flabels(const char *const *list)
{
    for (; *list; list++) flabel(*list);
}

/* Every byte of [a, b) as named fields: each DATA label with its declared width, and the
 * unlabelled bytes after it as Label+k (TRACE.md "Label ranges"). */
static void frange(uint16_t a, uint16_t b, const char *const *pointers)
{
    uint16_t p = a;
    const RefLabel *cur = 0;
    while (p < b) {
        const RefLabel *l = 0;
        for (size_t i = 0; i < nlabels; i++) if (labels[i].off == p) { l = &labels[i]; break; }
        if (l) {
            cur = l;
            int w = l->width ? l->width : 1;
            uint16_t next = b;
            for (size_t i = 0; i < nlabels; i++) if (labels[i].off > p) { next = labels[i].off; break; }
            if (next > b) next = b;
            if (w > next - p) w = next - p;
            int is_ptr = 0;
            for (const char *const *q = pointers; q && *q; q++) if (!strcmp(*q, l->name)) is_ptr = 1;
            if (is_ptr && w == 2) fptr(l->name, DW(p));
            else if (w == 1) f8(l->name, DB(p));
            else if (w == 2) f16(l->name, DW(p));
            else { addf(" %s=", l->name); for (int k = w - 1; k >= 0; k--) addf("%02X", DB((uint16_t)(p + k))); }
            p = (uint16_t)(p + w);
        } else {
            if (cur) addf(" %s+%X=%02X", cur->name, (unsigned)(p - cur->off), DB(p));
            else addf(" b%X=%02X", (unsigned)(p - a), DB(p));
            p++;
        }
    }
}

/* ---- sections ---------------------------------------------------------------------------- */
static const char *const core_fields[] = {
    "CurrentLevel", "ExpertMode", "DemoPlayback", "SpritePassCounter", "RandomSeed",
    "WindRandA", "WindRandB", "WindRandC", "WindRandWord", "SlowTickCount", 0 };
static const char *const input_fields[] = {
    "InputLeft", "InputRight", "InputUp", "InputDown", "InputFire", "InputLook", "LastScanCode", "InputLogCursor", 0 };
static const char *const player_fields[] = {
    "PlayerX", "PlayerY", "PlayerFrameWord", "PlayerVelX", "MotionShift", "PlayerFacing", "CurrentAnimId",
    "*PlayerAnimPtr", "PlayerVelY", "SubAnimKey", "PlayerHurtTimer", 0 };
static const char *const prog_fields[] = {
    "Lives", "Energy", "ScoreHigh", "ScoreLow", "ExtraLifeBlocks", "BonusLetterMask", "SpecialItemMask",
    "PlayerWeaponType", "PlayerAttackPower", "AltMomentumStep", "CheckpointX", "CheckpointY", "ItemTotal",
    "SecretCellTotal", "SecretCellsRevealed", "LevelItemTotal", "LevelItemsCollected", 0 };
static const char *const cam_fields[] = {
    "CameraCol", "CameraRow", "PrevCameraCol", "PrevCameraRow", "ColumnRing", "RowRing", "VisibleTileFlags",
    "MixedTileCount", "GridDirtyFlag", "ScrollAnimCounter", "AnimVisibleFlag", "*AnimRemapPtr",
    "*VScrollDirtyStepPtr", "CameraBandTopRow", "LevelStartX", "LevelStartY", "CameraRightLimitCol",
    "LevelFlags", "MapRows", "*ScriptPointer", "ScriptFrameCounter", 0 };
static const char *const misc_fields[] = {
    "BridgeDipTile", "*PopupRingHead", "WanderStepX", "WanderStepY", "FollowerOverlapMode", "*LastSpawnedChild",
    "LandingFlag", "LandingDepth", "EffectOriginX", "EffectOriginY", "EffectFrame", "LastEffectTick",
    "*LastDebrisSlot", "ScriptFrameFlags", "PlayerBoxSpawnIndex", "SpriteBankA", "SpriteBankB", "CeilingPushPtr", 0 };
static const char *const boss_pointers[] = { "BossAnimCursor", "BossAnimPtr", 0 };
static const char *const l9_pointers[] = { "Level9ScriptPtr", "Level9ScheduleCursor", 0 };

static const char *audio_kind(uint16_t k)
{
    static const char *n[] = { "?", "SFX", "SONG_BEGIN", "SONG_END", "OUTPUT_START", "OUTPUT_TOGGLE", "DEVICE", "OUTPUT_READY" };
    return k < 8 ? n[k] : "?";
}

static void sec_simple(const char *name, const char *const *fields)
{
    line_begin(name, -1); flabels(fields); line_end();
}

static void sec_input(void)
{
    line_begin("input", -1);
    addf(" keys=");
    int any = 0;
    for (int c = 1; c < 128; c++) if (ref_held[c]) { addf("%s%02X", any ? "," : "", c); any = 1; }
    if (!any) addf("-");
    flabels(input_fields);
    line_end();
}

static void sec_life(void)
{
    line_begin("life", -1);
    frange(DS_FineScroll, 0x6C0C, 0);
    line_end();
}

static void sec_prog(void)
{
    line_begin("prog", -1);
    flabels(prog_fields);
    addf(" ItemTallyCounts=");
    int any = 0;
    for (unsigned i = 0; i < 0x71; i++) {
        uint8_t c = DB((uint16_t)(DS_ItemTallyCounts + i));
        if (c) { addf("%s%02X:%02X", any ? "," : "", i, c); any = 1; }
    }
    if (!any) addf("-");
    line_end();
}

static void sec_audio(void)
{
    line_begin("audio", -1);
    addf(" n=%d", ref_naudio);
    if (ref_audio_overflow) addf(" overflow=%d", ref_audio_overflow);
    for (int i = 0; i < ref_naudio; i++) {
        const RefAudio *a = &ref_audio[i];
        addf(" %s:%04X", audio_kind(a->kind), a->id);
        if (a->src_kind) {
            char s[64];
            uint8_t k = a->src_kind & 0x7F;
            if (k == 1) snprintf(s, sizeof s, "player");
            else sym(a->src_ref, s, sizeof s);
            addf("@%s%s,%04X,%04X", s, (a->src_kind & 0x80) ? "/screen" : "", (uint16_t)a->x, (uint16_t)a->y);
        }
    }
    line_end();
}

/* render slots (RECORDS.INC RS_*, entities.md section 4) */
static void grp_slots(void)
{
    for (int i = 0; i < 116; i++) {
        uint16_t r = (uint16_t)(DS_RenderSlots + 0x12 * i);
        if (DW((uint16_t)(r + 4)) == 0xFFFF) continue;
        line_begin("slot", i);
        f16("x", DW(r)); f16("y", DW((uint16_t)(r + 2))); f16("f", DW((uint16_t)(r + 4))); f8("bl", DB((uint16_t)(r + 0x11)));
        if (i == 1) { /* the player record: see the player section */ }
        else if (i >= 2 && i <= 5) {
            f16("vx", DW((uint16_t)(r + 6))); f8("kind", DB((uint16_t)(r + 8))); fhex("b9", (uint16_t)(r + 9), 3);
            fptr("script", DW((uint16_t)(r + 0x0C))); f16("vy", DW((uint16_t)(r + 0x0E))); f8("b10", DB((uint16_t)(r + 0x10)));
        } else if (i >= 11 && i <= 22) {
            fptr("owner", DW((uint16_t)(r + 6))); f16("vx", DW((uint16_t)(r + 8))); f16("vy", DW((uint16_t)(r + 0x0A)));
            fptr("script", DW((uint16_t)(r + 0x0C))); f8("state", DB((uint16_t)(r + 0x0E)));
            f8("hp", DB((uint16_t)(r + 0x0F))); f8("cnt", DB((uint16_t)(r + 0x10)));
        } else if ((i >= 23 && i <= 54) || (i >= 75 && i <= 90)) {
            f16("vx", DW((uint16_t)(r + 6))); f8("b8", DB((uint16_t)(r + 8))); fptr("link", DW((uint16_t)(r + 9)));
            f8("bB", DB((uint16_t)(r + 0x0B))); f16("life", DW((uint16_t)(r + 0x0C))); f16("vy", DW((uint16_t)(r + 0x0E)));
            f8("b10", DB((uint16_t)(r + 0x10)));
        } else if (i >= 55 && i <= 74) {
            fhex("b6", (uint16_t)(r + 6), 3); fptr("link", DW((uint16_t)(r + 9))); fhex("bB", (uint16_t)(r + 0x0B), 6);
        } else fhex("raw", (uint16_t)(r + 6), 11);
        line_end();
    }
}

static void grp_dots(void)
{
    if (!ref_dots_valid) return;
    for (int i = 0; i < 20; i++) {
        const uint8_t *d = ref_dots + 6 * i;
        uint16_t x = (uint16_t)(d[0] | d[1] << 8);
        if (x == 0xFFFF) continue;
        line_begin("dot", i);
        f16("x", x); f16("y", (uint16_t)(d[2] | d[3] << 8)); f8("angle", d[4]); f8("dist", d[5]);
        line_end();
    }
}

static void grp_ffly(void)
{
    for (int i = 0; i < 20; i++) {
        uint16_t r = (uint16_t)(FIREFLIES + 8 * i);
        if (DW(r) == 0x55AA) continue;
        line_begin("ffly", i);
        f16("x", DW(r)); f16("y", DW((uint16_t)(r + 2))); f8("vx", DB((uint16_t)(r + 4))); f8("vy", DB((uint16_t)(r + 5)));
        f8("timer", DB((uint16_t)(r + 6))); f8("flee", DB((uint16_t)(r + 7)));
        line_end();
    }
}

static void grp_l5p(void)
{
    for (int i = 0; i < 5; i++) {
        uint16_t r = (uint16_t)(DS_L5Projectile + 0x0B * i);
        if (DW((uint16_t)(r + 4)) == 0xFFFF) continue;
        line_begin("l5p", i);
        f16("x", DW(r)); f16("y", DW((uint16_t)(r + 2))); f16("f", DW((uint16_t)(r + 4))); f16("vy", DW((uint16_t)(r + 6)));
        f16("drift", DW((uint16_t)(r + 8))); f8("step", DB((uint16_t)(r + 0x0A)));
        line_end();
    }
}

static void grp_ents(void)
{
    uint16_t a = ENTITY_ARENA;
    int i = 0;
    for (;;) {
        uint8_t stride = DB(a);
        if (stride >= 0x32 || stride < 0x0D || a + stride > ENTITY_ARENA + ENTITY_ARENA_N) break;
        line_begin("ent", i);
        f8("stride", stride); f8("kind", DB((uint16_t)(a + 1))); f16("sprite", DW((uint16_t)(a + 2)));
        f8("flags", DB((uint16_t)(a + 4))); f8("hp", DB((uint16_t)(a + 5))); f8("period", DB((uint16_t)(a + 6)));
        f8("timer", DB((uint16_t)(a + 7))); f8("score", DB((uint16_t)(a + 8))); fhex("pos", (uint16_t)(a + 9), 4);
        fhex("params", (uint16_t)(a + 0x0D), (unsigned)(stride - 0x0D));
        line_end();
        a = (uint16_t)(a + stride);
        i++;
    }
    line_begin("ents", -1);
    addf(" count=%d", i); f8("end", DB(a));
    line_end();
}

static void grp_terr(void)
{
    for (int i = 0; i < 16; i++) {
        uint16_t r = (uint16_t)(TERRAIN + 0x0F * i);
        if (DW((uint16_t)(r + 4)) == 0xFFFF) continue;
        line_begin("terr", i);
        f16("x", DW(r)); f16("y", DW((uint16_t)(r + 2))); f16("sprite", DW((uint16_t)(r + 4))); f8("flags", DB((uint16_t)(r + 6)));
        fhex("b7", (uint16_t)(r + 7), 8);
        line_end();
    }
}

static void grp_cave(void)
{
    line_begin("cave", -1); fhex("raw", CAVE_TRIGGERS, 20 * 7); line_end();
}

static void grp_prox(void)
{
    for (int i = 0; i < 15; i++) {
        uint16_t r = (uint16_t)(PROX_TRIGGERS + 0x0A * i);
        if (DW(r) == 0xFFFF) continue;
        line_begin("prox", i);
        f16("cell", DW(r)); f8("cols", DB((uint16_t)(r + 2))); f8("rows", DB((uint16_t)(r + 3)));
        f16("state", DW((uint16_t)(r + 4))); f16("cursor", DW((uint16_t)(r + 6))); f8("steps", DB((uint16_t)(r + 8)));
        f8("b9", DB((uint16_t)(r + 9)));
        line_end();
    }
}

static void grp_cells(void)
{
    for (int i = 0; i < 80; i++) {
        uint16_t r = (uint16_t)(SECRET_CELLS + 5 * i);
        if (DW((uint16_t)(r + 3)) == 0xFFFF) continue;
        line_begin("cell", i);
        f8("camo", DB(r)); f8("saved", DB((uint16_t)(r + 1))); f8("timer", DB((uint16_t)(r + 2))); f16("cell", DW((uint16_t)(r + 3)));
        line_end();
    }
}

static void grp_srcs(void)
{
    for (int i = 0; i < 70; i++) {
        uint16_t r = (uint16_t)(EFFECT_SOURCES + 7 * i);
        if (DW((uint16_t)(r + 4)) == 0xFFFF) continue;
        line_begin("src", i);
        f16("x", DW(r)); f16("y", DW((uint16_t)(r + 2))); f16("f", DW((uint16_t)(r + 4))); f8("sway", DB((uint16_t)(r + 6)));
        line_end();
    }
}

static void grp_boss(void)
{
    line_begin("boss", -1); frange(DS_BossMinX, 0x9203, 0); line_end();
    line_begin("bossws", -1); frange(DS_BossStateTimer, 0xA427, boss_pointers); line_end();
}

static void grp_l5(void)
{
    line_begin("l5", -1); frange(DS_Level5HitRecoil, 0xA32E, 0); line_end();
}

static void grp_l9(void)
{
    line_begin("l9", -1);
    fptr("Level9ScheduleCursor", DW(DS_Level9ScheduleCursor));
    frange(DS_Level9RepeatsLeft, 0xA51B, l9_pointers);
    line_end();
}

/* Raw hashes (TRACE.md): the flake table and the level map are hashed as bytes. */
static uint64_t hash_flakes(void)
{
    return ref_fnv(pre2_mem + lin(DATA_SEG, DS_FlakeTable), FLAKE_BYTES, REF_FNV0);
}
static uint64_t hash_map(void)
{
    uint32_t n = (uint32_t)DB(DS_MapRows) * 256u;
    return ref_fnv(pre2_mem + lin(DW(DS_LevelSegment), 0), n, REF_FNV0);
}

typedef void (*GroupFn)(void);
static const struct { const char *name; GroupFn fn; } groups[] = {
    { "slots", grp_slots }, { "dots", grp_dots }, { "ffly", grp_ffly }, { "l5p", grp_l5p }, { "ents", grp_ents },
    { "terr", grp_terr }, { "cave", grp_cave }, { "prox", grp_prox }, { "cells", grp_cells }, { "srcs", grp_srcs },
    { "boss", grp_boss }, { "l5", grp_l5 }, { "l9", grp_l9 },
};
#define NGROUPS (sizeof groups / sizeof groups[0])

void ref_dump_record(RefOut *o, char t, const char *k, int nested)
{
    out = o; tag = t; key = k;
    printing = 1;
    line_begin("core", -1); flabels(core_fields); addf(" SlowTickCount@begin=%04X", ref_slow_begin); line_end();
    sec_input();
    sec_simple("player", player_fields);
    if (!nested || o->nested_full) {
        sec_life();
        sec_prog();
    }
    sec_simple("cam", cam_fields);
    if (!nested || o->nested_full) sec_simple("misc", misc_fields);
    sec_audio();
    int full = o->level == LEVEL_FULL && (!nested || o->nested_full);
    uint64_t h[NGROUPS];
    for (size_t g = 0; g < NGROUPS; g++) {
        printing = full;
        group_hash = REF_FNV0;
        groups[g].fn();
        h[g] = group_hash;
    }
    printing = 1;
    line_begin("hash", -1);
    for (size_t g = 0; g < NGROUPS; g++) addf(" %s=%016llX", groups[g].name, (unsigned long long)h[g]);
    addf(" flakes=%016llX map=%016llX", (unsigned long long)hash_flakes(), (unsigned long long)hash_map());
    /* the hash line itself is not part of any group */
    fprintf(out->f, "%c %s %s\n", tag, key, body);
}

void ref_dump_everything(RefOut *o, char t, const char *k)
{
    int level = o->level, nf = o->nested_full;
    o->level = LEVEL_FULL; o->nested_full = 1;
    ref_dump_record(o, t, k, 0);
    o->level = level; o->nested_full = nf;
    out = o; tag = t; key = k; printing = 1;
    line_begin("flaketable", -1); fhex("raw", DS_FlakeTable, FLAKE_BYTES); line_end();
    uint32_t rows = DB(DS_MapRows);
    uint16_t seg = DW(DS_LevelSegment);
    for (uint32_t r = 0; r < rows; r++) {
        line_begin("maprow", (int)r);
        addf(" cells=");
        for (uint32_t c = 0; c < 256; c++) addf("%02X", pre2_mem[lin(seg, (uint16_t)(r * 256 + c))]);
        line_end();
    }
    line_begin("keytable", -1); fhex("raw", DS_KeyDownTable, 128); line_end();
}
