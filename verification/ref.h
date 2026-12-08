/* pre2-ref-trace: shared declarations (verification/README.md, verification/TRACE.md). */
#ifndef PRE2_REF_H
#define PRE2_REF_H
#include <stdint.h>
#include <stdio.h>

/* ---- scenario (ref_scenario.c) ---------------------------------------------------------- */

enum { START_NEW, START_CODE, START_POKE, START_DEMO, START_KEYS };

#define REF_MAX_RULES 256
#define REF_MAX_POKES 128
#define REF_MAX_TIMED 512
#define REF_ANY (-1)

typedef struct RefHold {
    int seg;                    /* level-start ordinal, REF_ANY = every segment */
    int32_t from, to;           /* tick range, inclusive; to < 0 = open */
    int32_t period, on_from, on_to;  /* period 0 = always; else (tick % period) in [on_from, on_to] */
    uint8_t codes[16];          /* scan codes held (make codes, 01h..7Fh) */
    int ncodes;
} RefHold;

typedef struct RefPoke {
    int seg;
    int32_t tick;
    char label[48];
    uint32_t value;
    int width;                  /* 1, 2, 4 bytes; 0 = the label's declared width */
} RefPoke;

/* A key event at a logical time (start keys: the front end and the screens by script). */
typedef struct RefTimedKey {
    uint64_t at_ms;
    uint8_t code;               /* make code */
    uint8_t down;
} RefTimedKey;

typedef struct RefScenario {
    char name[64];
    int start;                  /* START_* */
    int level;                  /* START_CODE / START_POKE: level id */
    int expert;                 /* START_NEW / START_CODE / START_POKE */
    int year, month, day;
    int32_t max_ticks;          /* main ticks traced in total (0 = no limit) */
    int max_segments;           /* stop at the LevelStart of this segment ordinal (0 = no limit) */
    int stop_at_frontend;       /* stop when the front end is entered again after gameplay */
    double max_seconds;         /* logical-time safety limit */
    uint32_t pause_ms;          /* length of a scheduled pause (P key) */
    RefHold holds[REF_MAX_RULES];
    int nholds;
    RefPoke pokes[REF_MAX_POKES];
    int npokes;
    RefTimedKey timed[REF_MAX_TIMED];
    int ntimed;
    int timing_fast;            /* timing fast: instant loads and free VGA bus (the native clock) */
} RefScenario;

int ref_scenario_load(RefScenario *s, const char *path);
/* The scan codes the schedule holds for gameplay tick `tick` of segment `seg`: out[128] = 0/1. */
void ref_scenario_keys(const RefScenario *s, int seg, int32_t tick, uint8_t out[128]);
/* Whether the tick-begin schedule releases `code` when it is held and not scheduled: every code,
 * except in start keys, where only the codes of the hold rules. */
int ref_scenario_manages(const RefScenario *s, int code);
/* Scan code of a key name (left, right, ..., sc:XX); -1 if unknown. */
int ref_key_code(const char *name);
const char *ref_key_name(int code);

/* ---- labels and dump (ref_dump.c) ------------------------------------------------------ */

typedef struct RefLabel { const char *name; uint16_t off; uint8_t width; } RefLabel;
typedef struct RefLabelType { const char *name; const char *type; } RefLabelType;

void ref_labels_init(void);
const RefLabel *ref_label_find(const char *name);
/* Declared width of a DATA label (1, 2, 4) from its ASM declaration, 0 if unknown. */
int ref_label_width(const RefLabel *l);

enum { LEVEL_BRIEF = 0, LEVEL_FULL = 1 };

typedef struct RefOut {
    FILE *f;
    int level;                  /* LEVEL_BRIEF / LEVEL_FULL */
    int nested_full;            /* nested-frame records at the full level */
} RefOut;

/* The audio commands since the previous record (filled by the audio sink). */
#define REF_MAX_AUDIO 128
typedef struct RefAudio { uint16_t kind, id; uint8_t src_kind; uint16_t src_ref; int16_t x, y; } RefAudio;
extern RefAudio ref_audio[REF_MAX_AUDIO];
extern int ref_naudio, ref_audio_overflow;

/* Chain dots as UpdateEffectParticles found them this tick (they are freed by it). */
extern uint8_t ref_dots[20 * 6];
extern int ref_dots_valid;

/* The keys the tracer holds for the current tick (scan codes). */
extern uint8_t ref_held[128];
extern uint16_t ref_slow_begin;    /* SlowTickCount at tick begin (TRACE.md "core") */

/* Writes one record: `tag` T/P/N, `key` "seg:tick" or "seg:tick/kind:n". `nested` selects the
 * nested-frame section set. */
void ref_dump_record(RefOut *o, char tag, const char *key, int nested);
/* Full dump of everything (also the raw tables) for --dump-tick. */
void ref_dump_everything(RefOut *o, char tag, const char *key);

uint64_t ref_fnv(const void *p, size_t n, uint64_t h);
#define REF_FNV0 1469598103934665603ull
#endif
