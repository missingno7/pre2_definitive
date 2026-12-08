/* Scenario files (verification/README.md, "Scenario files"). */
#include "ref.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *name; uint8_t code; } key_names[] = {
    { "left", 0x4B }, { "right", 0x4D }, { "up", 0x48 }, { "down", 0x50 },
    { "fire", 0x39 }, { "space", 0x39 }, { "enter", 0x1C }, { "look", 0x4C },
    { "pause", 0x19 }, { "p", 0x19 }, { "f1", 0x3B }, { "f2", 0x3C }, { "f3", 0x3D }, { "f4", 0x3E },
    { "ctrl", 0x1D }, { "alt", 0x38 }, { "w", 0x11 }, { "e", 0x12 },
};

int ref_key_code(const char *name)
{
    for (size_t i = 0; i < sizeof key_names / sizeof key_names[0]; i++)
        if (!strcmp(name, key_names[i].name)) return key_names[i].code;
    if (!strncmp(name, "sc:", 3)) {
        char *end;
        long v = strtol(name + 3, &end, 16);
        if (*end == 0 && v > 1 && v < 0x80) return (int)v;   /* 01h (ESC) would quit the program */
    }
    return -1;
}

const char *ref_key_name(int code)
{
    for (size_t i = 0; i < sizeof key_names / sizeof key_names[0]; i++)
        if (key_names[i].code == code) return key_names[i].name;
    return 0;
}

static int parse_range(const char *s, RefHold *h)
{
    char buf[64];
    snprintf(buf, sizeof buf, "%s", s);
    char *slash = strchr(buf, '/');
    h->period = 0;
    if (slash) {
        *slash = 0;
        if (sscanf(slash + 1, "%d:%d-%d", &h->period, &h->on_from, &h->on_to) != 3 || h->period <= 0) return -1;
    }
    if (!strcmp(buf, "*")) { h->from = 0; h->to = -1; return 0; }
    char *dash = strchr(buf, '-');
    if (!dash) { h->from = h->to = atoi(buf); return 0; }
    *dash = 0;
    h->from = atoi(buf);
    h->to = dash[1] ? atoi(dash + 1) : -1;
    return 0;
}

static int parse_seg(const char *s) { return !strcmp(s, "*") ? REF_ANY : atoi(s); }

static int fail(const char *path, int line, const char *msg)
{
    fprintf(stderr, "%s:%d: %s\n", path, line, msg);
    return -1;
}

int ref_scenario_load(RefScenario *s, const char *path)
{
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "unnamed");
    s->start = START_NEW;
    s->year = 1995; s->month = 6; s->day = 1;
    s->stop_at_frontend = 1;
    s->max_seconds = 900;
    s->pause_ms = 500;
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "cannot open scenario %s\n", path); return -1; }
    char line[1024];
    int ln = 0;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        char *tok[40];
        int n = 0;
        for (char *p = strtok(line, " \t\r\n"); p && n < 40; p = strtok(0, " \t\r\n")) tok[n++] = p;
        if (!n) continue;
        if (!strcmp(tok[0], "name") && n == 2) snprintf(s->name, sizeof s->name, "%s", tok[1]);
        else if (!strcmp(tok[0], "start") && n >= 2) {
            int want = 0;
            if (!strcmp(tok[1], "new")) { s->start = START_NEW; want = 3; }
            else if (!strcmp(tok[1], "code")) { s->start = START_CODE; want = 4; }
            else if (!strcmp(tok[1], "poke")) { s->start = START_POKE; want = 4; }
            else if (!strcmp(tok[1], "demo")) { s->start = START_DEMO; want = 2; }
            else if (!strcmp(tok[1], "keys")) { s->start = START_KEYS; want = 2; }
            else { fclose(f); return fail(path, ln, "start new|code|poke|demo|keys"); }
            if (n != want) { fclose(f); return fail(path, ln, "wrong number of start arguments"); }
            if (want == 4) s->level = (int)strtol(tok[2], 0, 0);
            if (want >= 3) {
                const char *m = tok[n - 1];
                if (!strcmp(m, "expert")) s->expert = 1;
                else if (!strcmp(m, "beginner")) s->expert = 0;
                else { fclose(f); return fail(path, ln, "mode must be beginner or expert"); }
            }
            if (s->start == START_CODE && (s->level < 0 || s->level > 9)) { fclose(f); return fail(path, ln, "code levels are 0..9"); }
            if (s->start == START_POKE && (s->level < 0 || s->level > 15)) { fclose(f); return fail(path, ln, "level ids are 0..15"); }
        }
        else if (!strcmp(tok[0], "date") && n == 4) { s->year = atoi(tok[1]); s->month = atoi(tok[2]); s->day = atoi(tok[3]); }
        else if (!strcmp(tok[0], "max-ticks") && n == 2) s->max_ticks = atoi(tok[1]);
        else if (!strcmp(tok[0], "max-segments") && n == 2) s->max_segments = atoi(tok[1]);
        else if (!strcmp(tok[0], "max-seconds") && n == 2) s->max_seconds = atof(tok[1]);
        else if (!strcmp(tok[0], "pause-ms") && n == 2) s->pause_ms = (uint32_t)atoi(tok[1]);
        else if (!strcmp(tok[0], "stop-at-frontend") && n == 2) s->stop_at_frontend = !strcmp(tok[1], "yes");
        else if (!strcmp(tok[0], "timing") && n == 2) s->timing_fast = !strcmp(tok[1], "fast");
        else if (!strcmp(tok[0], "key") && (n == 3 || n == 4)) {
            /* key MS NAME [tap|down|up]: tap = make at MS, break 100 ms later */
            int c = ref_key_code(tok[2]);
            if (c < 0) { fclose(f); return fail(path, ln, "unknown key"); }
            const char *how = n == 4 ? tok[3] : "tap";
            uint64_t at = (uint64_t)strtoull(tok[1], 0, 10);
            int down = !strcmp(how, "down"), up = !strcmp(how, "up"), tap = !strcmp(how, "tap");
            if (!down && !up && !tap) { fclose(f); return fail(path, ln, "key MS NAME [tap|down|up]"); }
            if (s->ntimed + 2 > REF_MAX_TIMED) { fclose(f); return fail(path, ln, "too many key events"); }
            if (down || tap) s->timed[s->ntimed++] = (RefTimedKey){ at, (uint8_t)c, 1 };
            if (up || tap) s->timed[s->ntimed++] = (RefTimedKey){ tap ? at + 100 : at, (uint8_t)c, 0 };
        }
        else if (!strcmp(tok[0], "hold") && n >= 4) {
            if (s->nholds >= REF_MAX_RULES) { fclose(f); return fail(path, ln, "too many hold rules"); }
            RefHold *h = &s->holds[s->nholds++];
            memset(h, 0, sizeof *h);
            h->seg = parse_seg(tok[1]);
            if (parse_range(tok[2], h)) { fclose(f); return fail(path, ln, "bad tick range"); }
            for (int i = 3; i < n && h->ncodes < 16; i++) {
                int c = ref_key_code(tok[i]);
                if (c < 0) { fclose(f); return fail(path, ln, "unknown key"); }
                h->codes[h->ncodes++] = (uint8_t)c;
            }
        }
        else if (!strcmp(tok[0], "poke") && n >= 4) {
            for (int i = 3; i < n; i++) {
                if (s->npokes >= REF_MAX_POKES) { fclose(f); return fail(path, ln, "too many pokes"); }
                RefPoke *p = &s->pokes[s->npokes++];
                memset(p, 0, sizeof *p);
                p->seg = atoi(tok[1]);
                p->tick = atoi(tok[2]);
                char *eq = strchr(tok[i], '=');
                if (!eq) { fclose(f); return fail(path, ln, "poke Label=value"); }
                *eq = 0;
                p->value = (uint32_t)strtoul(eq + 1, 0, 16);     /* values are hex */
                char *colon = strchr(tok[i], ':');
                if (colon) {
                    *colon = 0;
                    p->width = colon[1] == 'b' ? 1 : colon[1] == 'w' ? 2 : colon[1] == 'd' ? 4 : -1;
                    if (p->width < 0) { fclose(f); return fail(path, ln, "width suffix :b, :w or :d"); }
                }
                snprintf(p->label, sizeof p->label, "%s", tok[i]);
            }
        }
        else { fclose(f); return fail(path, ln, "unknown directive"); }
    }
    fclose(f);
    return 0;
}

void ref_scenario_keys(const RefScenario *s, int seg, int32_t tick, uint8_t out[128])
{
    memset(out, 0, 128);
    for (int i = 0; i < s->nholds; i++) {
        const RefHold *h = &s->holds[i];
        if (h->seg != REF_ANY && h->seg != seg) continue;
        if (tick < h->from || (h->to >= 0 && tick > h->to)) continue;
        if (h->period) {
            int32_t ph = tick % h->period;
            if (ph < h->on_from || ph > h->on_to) continue;
        }
        for (int k = 0; k < h->ncodes; k++) out[h->codes[k]] = 1;
    }
}

int ref_scenario_manages(const RefScenario *s, int code)
{
    if (s->start != START_KEYS) return 1;
    for (int i = 0; i < s->nholds; i++)
        for (int k = 0; k < s->holds[i].ncodes; k++)
            if (s->holds[i].codes[k] == code) return 1;
    return 0;
}
