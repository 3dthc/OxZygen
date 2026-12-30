/* OxZygen engine: two sound slots, effects, the orb.
 *
 * Slots A and B each pick one sound and have an Octave, three knobs that mean what that sound needs, and a Level:
 *   Choir    Vowel (ah -> oh -> ih), Spread (singers apart in pitch and stereo), Attack (the swell)
 *            three recorded singers (Claudia, Mirko, Sven) on the notes each covers
 *   Vowels   Morph (u-o-a-e-i), Formant (voice size), Attack: formant synthesis, two glottal oscillators
 *   Flute, Ocarina, Sax   Vibrato (recorded vibrato fades in), Breath (noise), Tone: recorded winds, soft/loud by velocity
 *   Bells    Strike (brightness, mallet), Decay, Shimmer (beating): eight church-bell partials (modal synthesis)
 *   Wind     Density, Drift, Width: pitched wind on the note's harmonics plus a granular cloud of choir whispers
 *   Texture  Grain (20-400 ms), Pitch (-24..+24 in musical steps), Smear: granular voices
 * Player macros: Blend (A <-> B), Breath (breathiness), Attack and Release (scale every sound's envelope),
 * Air (top lift), Dark (low-pass), Space (reverb), Motion (vibrato, drift, vowel sway, orb speed).
 * Effects (FX page): Drive -> Dark/Air -> ping-pong Delay -> 8-line reverb; the Sub follows the lowest held key
 * (Drop glides it into pitch) and is added after the reverb so it stays dry. Output level last.
 *
 * Samples: <plugin folder>/samples (MODULE_SUBDIR), prepared by samples/prepare.py: mono 16-bit with baked loops,
 * listed in manifest.txt. They load once per process on a background thread and are shared by every instance.
 * The vents: display-only meter "orb" (24 glow levels following the output), stepped here and reported via display_rev.
 *
 * Presets (presets_tab.h, from presets.json) are applied here: the "preset" parameter (MPC's PRESET menu, a host's
 * program list), the name strip's prev / next on the PLAYER page and the BROWSE page's lists all go through
 * apply_preset(). BROWSE: categories on the left (cat_N, tapped by the cpick_N pads over them), that category's presets
 * on the right, ROWS to a page (row_N, rpick_N); "<key>_on" lights the listed category and the loaded preset. */
#define _GNU_SOURCE  /* SCHED_IDLE (loader priority) is a GNU extension */
#include <math.h>
#include <time.h>
#include <pthread.h>
#include <sched.h>
#ifndef _WIN32
#include <sys/resource.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "engine.h"
/* the samples ship as FLAC (lossless, half the size of WAV): decoded once, on the loader thread */
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_OGG
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "dr_flac.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "params.h"
#include "presets_tab.h"

#define SR 44100.0f
#define MAXV 32              /* voices: one per slot per note */
#define MAXSRC 6             /* sample players per voice: 3 singers x 2 vowels */
#define VENT_LEVELS 24

/* ---------- sample bank: loaded once, shared by all instances ---------- */
enum { G_CLA_AH, G_CLA_OH, G_CLA_IH, G_MIR_AH, G_MIR_OH, G_MIR_IH, G_SVE_AH, G_SVE_OH, G_SVE_IH,
       G_FL_P, G_FL_F, G_FL_VIB, G_OC_STD, G_OC_VIB, G_SAX_P, G_SAX_F,
       G_CL_P, G_CL_F, G_OB_P, G_OB_F, G_OB_VIB, G_HORN_P, G_HORN_F, G_MTR_P, G_MTR_F, G_TBN_P, G_TBN_F,
       G_STR_VLN, G_STR_VLA, G_STR_VC, G_TRM_VLN, G_TRM_VLA, G_TRM_VC,
       G_TUB_P, G_TUB_F, G_VIB_P, G_VIB_F, G_BVIB, G_GLASS,
       G_PNO, G_EP, G_HARP, G_GLK_P, G_GLK_F, G_CHIME, G_KAL, G_MAR_P, G_MAR_F,
       G_HARM, G_MBIRA, G_DANT,
       G_GTR, G_SITAR, G_SHANAI, G_BALA_P, G_BALA_F, G_FDRUM, G_GONG,
       G_BSN_P, G_BSN_F, G_PICC, G_REC, G_TSX_P, G_TSX_F, G_TUBA_P, G_TUBA_F, G_FID_P, G_FID_F, G_DB_P, G_DB_F,
       G_HPSI, G_ORGAN, G_HBELL, G_DIDG, NGROUPS };   /* 0.8.3 classical and world round (CC0) */   /* 0.8.3 Guitars and World (CC0) */   /* 0.8.3: harmonica (Super 64), mbira, dan tranh (CC0) */   /* keys and mallets: 0.7.6 */
static const char *GROUP_NAMES[NGROUPS] = {
    "choir/claudia_ah", "choir/claudia_oh", "choir/claudia_ih", "choir/mirko_ah", "choir/mirko_oh", "choir/mirko_ih",
    "choir/sven_ah", "choir/sven_oh", "choir/sven_ih", "flute/nv_p", "flute/nv_f", "flute/vib",
    "ocarina/std", "ocarina/vib", "sax/p", "sax/f",
    "clarinet/p", "clarinet/f", "oboe/nv_p", "oboe/nv_f", "oboe/vib", "horn/p", "horn/f", "mtrumpet/p", "mtrumpet/f",
    "trombone/p", "trombone/f", "strings/vln", "strings/vla", "strings/vc", "trem/vln", "trem/vla", "trem/vc",
    "tubular/p", "tubular/f", "vibes/p", "vibes/f", "bowedvibes/std", "glass/std",
    "piano/std", "epiano/std", "harp/std", "glock/p", "glock/f", "chimes/std", "kalimba/std", "marimba/p", "marimba/f",
    "harmonica/std", "mbira/std", "dantranh/std",
    "guitar/std", "sitar/std", "shanai/std", "balafon/p", "balafon/f", "framedrum/std", "gong/std",
    "bassoon/p", "bassoon/f", "piccolo/std", "recorder/std", "tenorsax/p", "tenorsax/f", "tuba/p", "tuba/f", "fiddle/p", "fiddle/f",
    "dbass/p", "dbass/f", "harpsichord/std", "organ/std", "handbells/std", "didgeridoo/std"};

/* pitch = root + cents/100; a one-shot (struck) zone plays to its end and stops instead of looping */
#define LF_MAX 1024           /* Lo-Fi wobble line: up to ~23 ms */
typedef struct { float pitch; int ls, le, frames, oneshot; int16_t *pcm; } zone_t;
typedef struct { zone_t *z; int n; } group_t;
typedef struct { group_t g[NGROUPS]; float lo[3], hi[3], glo[NGROUPS], ghi[NGROUPS]; long bytes; int ok; char err[96]; } bank_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_refs;
static pthread_t g_loader;
static int g_loader_started;
static bank_t *g_bank;           /* set (atomically) once loaded */
static char g_dir[512];

static int16_t *load_wav(const char *path, int *frames) {
    size_t pl = strlen(path);
    if (pl > 5 && !strcmp(path + pl - 5, ".flac")) {   /* mono 16-bit FLAC: the samples as shipped */
        unsigned ch = 0, sr = 0;
        drflac_uint64 n = 0;
        drflac_int16 *d = drflac_open_file_and_read_pcm_frames_s16(path, &ch, &sr, &n, NULL);
        if (!d || ch != 1 || n == 0 || n > 0x7ffffff0) { drflac_free(d, NULL); return NULL; }
        int16_t *pcm = malloc(((size_t)n + 2) * sizeof *pcm);   /* two zero frames past the end, as the WAV path gives */
        if (pcm) { memcpy(pcm, d, (size_t)n * sizeof *pcm); pcm[n] = pcm[n + 1] = 0; *frames = (int)n; }
        drflac_free(d, NULL);
        return pcm;
    }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    unsigned char h[12];
    int16_t *pcm = NULL;
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
        unsigned char ck[8];
        while (fread(ck, 1, 8, f) == 8) {
            unsigned len = ck[4] | ck[5] << 8 | ck[6] << 16 | (unsigned)ck[7] << 24;
            if (!memcmp(ck, "data", 4)) {
                pcm = malloc(len + 8);
                if (pcm && fread(pcm, 1, len, f) == len) { *frames = (int)(len / 2); pcm[*frames] = pcm[*frames + 1] = 0; }
                else { free(pcm); pcm = NULL; }
                break;
            }
            fseek(f, (long)(len + (len & 1)), SEEK_CUR);
        }
    }
    fclose(f);
    return pcm;
}

static int cmp_zone(const void *a, const void *b) {
    float d = ((const zone_t *)a)->pitch - ((const zone_t *)b)->pitch;
    return (d > 0) - (d < 0);
}

/* One manifest line to decode. The loader reads the manifest, then several threads decode the files (FLAC decoding is
 * most of the load time; MPC has 4 cores, all idle-priority here), and the zones are filed in manifest order. */
typedef struct { int gi, root, ls, le, got; float cents; char file[256]; int16_t *pcm; } job_t;
static job_t *g_jobs;
static int g_njobs, g_next;
static void idle_prio(void) {   /* never preempt the audio thread: SCHED_IDLE, with a soft nice fallback */
#ifdef SCHED_IDLE   /* Linux (MPC); macOS and Windows have no SCHED_IDLE */
    struct sched_param sp = {0};
    pthread_setschedparam(pthread_self(), SCHED_IDLE, &sp);
#endif
#ifndef _WIN32
    setpriority(PRIO_PROCESS, 0, 19);
#endif
}
static void *decoder(void *arg) {
    if (arg) idle_prio();
    char path[1024];
    for (;;) {
        int k = __atomic_fetch_add(&g_next, 1, __ATOMIC_RELAXED);
        if (k >= g_njobs) break;
        snprintf(path, sizeof path, "%s/%s", g_dir, g_jobs[k].file);
        g_jobs[k].pcm = load_wav(path, &g_jobs[k].got);
    }
    return NULL;
}
#define DECODERS 3   /* helper threads, besides the loader itself */

static void *loader(void *arg) {
    (void)arg;
    idle_prio();
    bank_t *b = calloc(1, sizeof *b);
    char path[1024], line[512];
    snprintf(path, sizeof path, "%s/manifest.txt", g_dir);
    FILE *m = fopen(path, "r");
    if (!m) { snprintf(b->err, sizeof b->err, "samples not found"); __atomic_store_n(&g_bank, b, __ATOMIC_RELEASE); return NULL; }
    int cap[NGROUPS] = {0}, jcap = 0;
    g_jobs = NULL; g_njobs = 0; g_next = 0;
    while (fgets(line, sizeof line, m)) {
        job_t j = {0};
        char inst[32], var[32];
        int frames;
        if (line[0] == '#' || sscanf(line, "%31s %31s %d %f %d %d %d %255s", inst, var, &j.root, &j.cents, &j.ls, &j.le, &frames, j.file) != 8)
            continue;
        char gname[80];
        snprintf(gname, sizeof gname, "%s/%s", inst, var);
        j.gi = -1;
        for (int i = 0; i < NGROUPS; i++) if (!strcmp(GROUP_NAMES[i], gname)) j.gi = i;
        if (j.gi < 0) continue;
        if (g_njobs == jcap) { jcap = jcap ? jcap * 2 : 256; job_t *nj = realloc(g_jobs, jcap * sizeof *nj); if (!nj) break; g_jobs = nj; }
        g_jobs[g_njobs++] = j;
    }
    fclose(m);
    pthread_t th[DECODERS];
    int nth = 0;
    for (int i = 0; i < DECODERS; i++) if (pthread_create(&th[nth], NULL, decoder, (void *)1) == 0) nth++;
    decoder(NULL);
    for (int i = 0; i < nth; i++) pthread_join(th[i], NULL);
    for (int k = 0; k < g_njobs; k++) {
        job_t *j = &g_jobs[k];
        int16_t *pcm = j->pcm;
        int got = j->got, ls = j->ls, le = j->le, gi = j->gi;
        if (!pcm) continue;
        if (le > got) le = got;
        int oneshot = ls >= le;                          /* manifest: loop_start == loop_end for struck sounds */
        if (oneshot) { ls = le = got; }
        else pcm[le] = pcm[ls], pcm[le + 1] = pcm[ls + 1];   /* the interpolator reads 2 past the loop end: continue the loop */
        group_t *g = &b->g[gi];
        if (g->n == cap[gi]) { cap[gi] = cap[gi] ? cap[gi] * 2 : 16; g->z = realloc(g->z, cap[gi] * sizeof *g->z); }
        g->z[g->n++] = (zone_t){j->root + j->cents / 100.0f, ls, le, got, oneshot, pcm};
        b->bytes += (long)got * 2;
    }
    free(g_jobs); g_jobs = NULL; g_njobs = 0;
    for (int i = 0; i < NGROUPS; i++) {
        if (b->g[i].n) qsort(b->g[i].z, b->g[i].n, sizeof(zone_t), cmp_zone);
        b->glo[i] = b->g[i].n ? b->g[i].z[0].pitch : 999;
        b->ghi[i] = b->g[i].n ? b->g[i].z[b->g[i].n - 1].pitch : -999;
    }
    for (int s = 0; s < 3; s++) {   /* each singer's range over its vowels */
        b->lo[s] = 999; b->hi[s] = -999;
        for (int v = 0; v < 3; v++) {
            group_t *g = &b->g[s * 3 + v];
            if (!g->n) continue;
            if (g->z[0].pitch < b->lo[s]) b->lo[s] = g->z[0].pitch;
            if (g->z[g->n - 1].pitch > b->hi[s]) b->hi[s] = g->z[g->n - 1].pitch;
        }
    }
    b->ok = b->bytes > 0;
    if (!b->ok) snprintf(b->err, sizeof b->err, "no samples loaded");
    __atomic_store_n(&g_bank, b, __ATOMIC_RELEASE);
    return NULL;
}

static void bank_free(bank_t *b) {
    if (!b) return;
    for (int i = 0; i < NGROUPS; i++) { for (int k = 0; k < b->g[i].n; k++) free(b->g[i].z[k].pcm); free(b->g[i].z); }
    free(b);
}

static const zone_t *nearest(const bank_t *b, int gi, float pitch) {
    const group_t *g = &b->g[gi];
    if (!g->n) return NULL;
    int best = 0;
    float bd = 1e9f;
    for (int i = 0; i < g->n; i++) { float d = fabsf(g->z[i].pitch - pitch); if (d < bd) { bd = d; best = i; } }
    return &g->z[best];
}

/* ---------- reverb: 4 input allpasses into an 8-line feedback delay network ---------- */
#define FDN 8
#define AP 4
static const float FDN_MS[FDN] = {29.7f, 37.1f, 41.1f, 43.7f, 53.0f, 59.9f, 67.7f, 73.1f};
static const float AP_MS[AP] = {4.7f, 3.6f, 12.7f, 9.3f};
#define FDN_MAX 5600         /* longest line 73.1 ms x 1.7 size at 44.1 kHz, plus modulation */
#define PRE_MAX 2048

typedef struct {
    float line[FDN][FDN_MAX]; int wp[FDN]; float lp[FDN];
    float ap[AP][1024]; int apw[AP];
    float pre[PRE_MAX]; int prew;
    float lfo;
} reverb_t;

static inline float rd_frac(const float *buf, int n, int wp, float delay) {
    float p = (float)wp - delay;
    if (p < 0) p += n;
    if (p >= n) p = 0;            /* a hair below 0 rounds up to n itself */
    int i = (int)p, j = i + 1 < n ? i + 1 : 0;
    float fr = p - i;
    return buf[i] + (buf[j] - buf[i]) * fr;
}


/* ---------- small DSP helpers ---------- */
typedef struct { float ic1, ic2; } svf_t;                       /* TPT state-variable filter (Zavalishin) */
typedef struct { float a1, a2, a3, k; } svfc_t;
static inline svfc_t svf_coef(float f, float q) {
    if (f > 0.45f * SR) f = 0.45f * SR;
    if (f < 10.0f) f = 10.0f;
    svfc_t c;
    float g = tanf((float)M_PI * f / SR);
    c.k = 1.0f / q;
    c.a1 = 1.0f / (1.0f + g * (g + c.k)); c.a2 = g * c.a1; c.a3 = g * c.a2;
    return c;
}
static inline float svf_bp(svf_t *s, const svfc_t *c, float x) {   /* band-pass, unity gain at the centre */
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2 * v1 - s->ic1; s->ic2 = 2 * v2 - s->ic2;
    return v1 * c->k;
}
static inline float svf_lp(svf_t *s, const svfc_t *c, float x) {
    float v3 = x - s->ic2, v1 = c->a1 * s->ic1 + c->a2 * v3, v2 = s->ic2 + c->a2 * s->ic1 + c->a3 * v3;
    s->ic1 = 2 * v1 - s->ic1; s->ic2 = 2 * v2 - s->ic2;
    return v2;
}
static inline float polyblep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float softclip(float x) {
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
static inline unsigned rnd(unsigned *st) { *st ^= *st << 13; *st ^= *st >> 17; *st ^= *st << 5; return *st; }
static inline float frand(unsigned *st) { return (rnd(st) >> 8) * (1.0f / 16777216.0f); }        /* 0..1 */
static inline float nrand(unsigned *st) { return frand(st) * 2.0f - 1.0f; }                      /* -1..1 */
static float HANN[257];
/* A4 Tune: the reference pitch, 415..466 Hz (440 standard). Set from the instance at the top of midi() and
   render(), which run on one thread, so every pitch below (samples and synthesis) follows it. */
static float g_tune = 1.0f;
static inline void set_tune(float hz) { g_tune = hz > 400.0f ? hz / 440.0f : 1.0f; }
static float note_hz(float n) { return 440.0f * g_tune * exp2f((n - 69.0f) / 12.0f); }

/* ---------- voices ---------- */
#define NP 8                 /* bell partials */
#define NGRAIN 6             /* grains per voice */
enum { L_CHOIR, L_VOWELS, L_WINDS, L_BELLS, L_SCAPE, L_TEXTURE, L_STRINGS, L_SAMPLED, L_SYNTH, NLAYERS };

typedef struct { const zone_t *z; int i, done; float fr, inc_base, inc, g, gl, gr; } src_t;
typedef struct { const zone_t *z; float pos, inc, ph, dph, gl, gr; int on; } grain_t;

typedef struct {
    int active, note, key, slot, inst, layer, held, pedal;   /* note: key + the slot's octave */
    float vel, vg, env, att, t, lfo, drift, pan;   /* vg: velocity gain */
    float ds;                        /* FX 2 Decay / Sustain: 1 at the note-on, falling to Sustain while held */
    float press, prs;                /* pad pressure: this note's own (poly aftertouch), and the smoothed amount used */
    unsigned age, seed;
    /* sample layers (choir, winds) */
    int nsrc;
    src_t s[MAXSRC];
    float tone_l, tone_r;
    svf_t breath;
    /* vowels */
    float ph[2], glot;
    svf_t fm[4];
    /* bells */
    float pc[NP], ps[NP], pa[NP], pdec[NP], beat[NP], click;
    float cons, bhp, blp, blp2;          /* Vowels: strength of the sung "d" onset, and its burst filter */
    /* soundscape and texture */
    grain_t gr[NGRAIN];
    int next_grain;
    svf_t wind[3], airband;
    float gust, gust_ph, wdrift[3];
    /* sampled extras: tremolo phase (Shimmer), damping (Decay) */
    float trem_ph;
    /* synth */
    float sph[3], pwm_ph, glide, fenv;
    svf_t flt[2];
    int fstage;
} voice_t;

/* the Juno-style chorus: two modulated delays per slot, one triangle LFO */
#define CH_MAX 2048
typedef struct { float l[CH_MAX], r[CH_MAX]; int w; float ph; } chorus_t;

/* one slot's settings, read once per block */
/* every sound, in the order of the a_sound/b_sound options */
enum { S_OFF, S_CHOIR, S_VOWELS, S_FLUTE, S_OCARINA, S_SAX, S_CLARINET, S_OBOE, S_HORN, S_MTRUMPET, S_TROMBONE,
       S_STRINGS, S_TREMOLO, S_CHURCH, S_TUBULAR, S_VIBES, S_BOWEDVIBES, S_GLASS, S_SYNPAD, S_SYNLEAD, S_SYNBRASS, S_DARKPAD,
       S_WIND, S_TEXTURE, S_HARMONICA, S_PIANO, S_EPIANO, S_HARP, S_GLOCK, S_CHIMES, S_KALIMBA, S_MARIMBA,
       S_MBIRA, S_DANTRANH,
       S_PAD_SYNTH, S_PAD_DARK, S_PAD_BREATH, S_PAD_GLASS, S_PAD_SUSTAIN,
       S_GUITAR, S_SITAR, S_SHANAI, S_BALAFON, S_FRAMEDRUM, S_GONG,
       S_BASSOON, S_PICCOLO, S_RECORDER, S_TENORSAX, S_TUBA, S_FIDDLE, S_DBASS, S_HARPSI, S_ORGAN, S_HANDBELLS, S_DIDGE, NSOUNDS };   /* 0.8.3: guitar ends Strings; World */   /* 0.8.4: Pads block: synth, dark and breath pads (synth engine), glass and sustain (aliases of the Bells glass and Strings sustain) */   /* 0.8.3: harmonica sits in Air, mbira and dan tranh end Mallets */
#define NCATS 12
/* each category's sounds, in its selector's order (a category's sounds need not sit together in S_*: new ones are
 * appended there, so the option numbers saved projects hold never move) */
#define CAT_MAX 9
static const int CAT_SOUNDS[NCATS][CAT_MAX] = {
    {S_OFF}, {S_CHOIR, S_VOWELS}, {S_FLUTE, S_OCARINA, S_SAX, S_CLARINET, S_OBOE, S_BASSOON, S_PICCOLO, S_RECORDER, S_TENORSAX},
    {S_HORN, S_MTRUMPET, S_TROMBONE, S_TUBA},
    {S_STRINGS, S_TREMOLO, S_GUITAR, S_FIDDLE, S_DBASS}, {S_CHURCH, S_TUBULAR, S_VIBES, S_BOWEDVIBES, S_GLASS, S_HANDBELLS},
    {S_SYNPAD, S_SYNLEAD, S_SYNBRASS}, {S_WIND, S_TEXTURE, S_HARMONICA},   /* the dark pad lives in Pads (0.8.3) */ {S_PIANO, S_EPIANO, S_HARP, S_HARPSI, S_ORGAN},
    {S_GLOCK, S_CHIMES, S_KALIMBA, S_MARIMBA, S_MBIRA, S_DANTRANH},
    {S_PAD_SYNTH, S_PAD_DARK, S_PAD_BREATH, S_PAD_GLASS, S_PAD_SUSTAIN},
    {S_SITAR, S_SHANAI, S_BALAFON, S_FRAMEDRUM, S_GONG, S_DIDGE}};
static const int CAT_COUNT[NCATS] = {1, 2, 9, 4, 5, 6, 3, 3, 5, 6, 5, 6};
typedef struct { int type, layer, inst, oct; float k1, k2, k3, gain; } slot_t;   /* type: the sound (S_*) */

typedef struct {
    float val[NPARAMS];
    slot_t slot[2];
    voice_t v[MAXV];
    unsigned clock, noise;
    int pedal_down;
    float bend, modwheel;
    float chan_press;                /* channel aftertouch (MPC's pads: Channel), 0..1 */
    unsigned char keys[128];          /* held keys, for the sub */
    float kvel[128];                  /* the velocity each held key went down with (the sequencer plays them back) */
    /* the sequencer (0.8.3): held keys feed a tempo-synced pattern instead of sounding directly */
    double seq_free;                  /* steps counted while the host is stopped */
    long seq_last, seq_count;         /* the step last played; steps played since the keys went down */
    int seq_notes[64], seq_n, seq_gated, seq_mode_was;
    unsigned char latch[128];        /* SEQ Hold: the chord that keeps playing after the keys are let go */
    int latch_n, latch_fresh;        /* latch_fresh: every key was up, so the next key starts a new chord */
    double seq_tstart, seq_len;      /* where the step's note started and how long its step is (in steps; swing) */
    int fx_page;                     /* FX 1 or FX 2 (the skin's fx_look), not saved */
    unsigned seq_rnd;
    svf_t flt[2]; float flt_fc, flt_ph, air_l, air_r;   /* Filter and Air */
    reverb_t *rv;
    chorus_t *ch[2];
    float bus_l[2][128], bus_r[2][128];      /* synth voices per slot, before their chorus */
    unsigned key_time[128];                  /* when each key went down, for the mono lead's note priority */
    /* delay */
    float *dly_l, *dly_r, dly_time, dly_lp_l, dly_lp_r;
    int dly_w;
    /* drive */
    float drv_lp_l, drv_lp_r;
    float vel_extra;          /* Velocity above 50: extra depth for the note being started */
    float lf_buf[2][LF_MAX]; int lf_w; float lf_ph, lf_ph2, lf_hold_l, lf_hold_r, lf_cnt, lf_lp_l, lf_lp_r, lf_lp2_l, lf_lp2_r;
    /* sub */
    float sub_ph, sub_env, sub_note, sub_glide, sub_hz;
    int sub_target;
    /* orb */
    float energy, orb_t;
    int orb_phase, orb_frame;
    unsigned rev;
    int fav_gen;                     /* the shared stars' g_fav_gen this instance last mirrored */
    /* presets and the BROWSE page */
    int view;                 /* the category listed: 0 = ALL, 1..NBCAT = PRESET_CAT + 1 */
    int page;                 /* the page of that list shown */
    int pre_view, pre_page;   /* where the list was when the filter went on: the filter's off returns there */

    double tap_t[NPARAMS];    /* when each pad was last tapped (MPC echoes a tap; one within TAP_S is that echo) */
    double quiet_until;       /* after opening or a restore: pads ignore the values a project puts back */
    double bpm, ppq, mph;          /* the host's tempo and song position (song_pos), the synced Motion phase (cycles) */
    int playing, stop_req;
} oxz_t;

#define DLY_MAX 92610          /* 2.1 s: a synced half note down to 60 BPM */

static int idx_of(const char *key) {
    for (int i = 0; i < NPARAMS; i++) if (!strcmp(PARAMS[i].key, key)) return i;
    return -1;
}
#define P(name) (s->val[I_##name] * 0.01f)
/* an FX 2 knob over a built-in amount: 0 none, 50 the amount as designed, 100 hi */
static float knob3(float x, float stock, float hi) { return x <= 0.5f ? stock * 2.0f * x : stock + (x - 0.5f) * 2.0f * (hi - stock); }
#define NWAVE 4
static const char *WAVE_NAME[NWAVE] = {"AS DESIGNED", "SAW", "SQUARE", "PWM"};
static int I_master, I_velocity, I_breath, I_attack, I_release, I_air, I_dark, I_lofi, I_motion,
    I_rv_size, I_rv_decay, I_rv_mix, I_dl_time, I_dl_feedback, I_dl_mix, I_dr_amount, I_dr_tone, I_dr_mix,
    I_sb_level, I_sb_tune, I_sb_drop, I_orb, I_a4;
static int I_cat[2], I_sel[2][NCATS], I_sound[2], I_oct[2], I_k1[2], I_k2[2], I_k3[2], I_level[2];
static int I_dl_sync, I_mo_sync, I_ds_prev, I_ds_next, I_ds_name, I_ms_prev, I_ms_next, I_ms_name;
static int I_seq, I_seq_rate, I_seq_gate, I_seq_oct, I_sq_prev, I_sq_next, I_sq_name, I_sr_prev, I_sr_next, I_sr_name;
static int I_seq_hold, I_seq_swing, I_seq_accent, I_hd_prev, I_hd_next, I_hd_name;   /* SEQ: hold (latch), swing, accent */
static int I_env_decay, I_env_sustain, I_vib_depth, I_vib_rate, I_flt_res, I_flt_lfo, I_flt_rate;   /* FX 2 */
static int I_at_depth;   /* Pressure: what pad pressure does (0: nothing, as before) */
static int I_env_view, I_vib_view, I_flt_view, I_wave_view;   /* FX 2's pictures: the knobs, quantised */
static int I_syn_wave, I_syn_detune, I_syn_sub, I_syn_fenv, I_wv_prev, I_wv_next, I_wv_name, I_fxp_1, I_fxp_2, I_fx_look;
static int I_theme, I_th_prev, I_th_next, I_th_name, I_look[2], I_lbl[2];
#define NTHEME 9
static const char *THEME_NAME[NTHEME] = {"ALUMINUM", "GREEN", "NAVY", "GRAPHITE", "NEBULA", "GOLD", "VIOLET", "CRIMSON", "AMBER"};
#define NBCAT 15                        /* the browser's categories, after ALL: 15 (PADS, WORLD, SEQUENCES, SCAPES: 0.8.3) */
#define FAV_BITS 19
#define NFAV 22
static int I_br_cat, I_br_preset, I_br_none;   /* BROWSE Q-Links: a category, a preset, one click per step */
static int I_br_star, I_br_filter, I_fav[NFAV], I_cat13, I_cat14, I_star1, I_stpick, I_ftpick;   /* star_1 / stpick: the star as a one-cell tile (0.8.3) */   /* cat_13 and cat_14: the empty cells of the category grid */
static int I_preset, I_p_name, I_p_prev, I_p_next, I_b_head, I_b_page, I_pg_prev, I_pg_next, I_cat1, I_row1, I_cpick1, I_rpick1, I_catk[NBCAT + 1], I_cpk[NBCAT + 1];
static int I_rowb1, I_rowc1, I_catb1, I_catb2;   /* Browse's smaller text layers: rows at 27 / 26 px, the two long bank names */
static int PRESET_IDX[NPRESET_KEYS];   /* PRESET_KEYS as parameter indices */
#define ROWS 24                        /* presets on one page of the list: 3 columns of 8 */
#define ROWKEYS 24                     /* row_N / rpick_N params there are (append-only: 17-24 stay, unused) */
static const char *BCAT_NAME[NBCAT + 1] = {"ALL", "VOICES", "WINDS", "BRASS", "STRINGS", "BELLS", "SYNTH", "AIR", "NOIR", "ASTRO", "GEMS", "KEYS", "PADS", "WORLD", "SEQUENCES", "SOUNDSCAPES"};
static int g_idx_done;
static void init_idx(void) {
    if (g_idx_done) return;
#define X(n) I_##n = idx_of(#n)
    X(master); X(velocity); X(breath); X(attack); X(release); X(air); X(dark); X(lofi); X(motion);
    X(rv_size); X(rv_decay); X(rv_mix); X(dl_time); X(dl_feedback); X(dl_mix); X(dr_amount); X(dr_tone); X(dr_mix);
    X(sb_level); X(sb_tune); X(sb_drop); X(orb); X(a4);
    X(theme); X(th_prev); X(th_next); X(th_name);
    X(dl_sync); X(mo_sync); X(ds_prev); X(ds_next); X(ds_name); X(ms_prev); X(ms_next); X(ms_name);
    X(seq); X(seq_rate); X(seq_gate); X(seq_oct); X(sq_prev); X(sq_next); X(sq_name); X(sr_prev); X(sr_next); X(sr_name);
    X(seq_hold); X(seq_swing); X(seq_accent); X(hd_prev); X(hd_next); X(hd_name);
    X(env_decay); X(env_sustain); X(vib_depth); X(vib_rate); X(flt_res); X(flt_lfo); X(flt_rate);
    X(syn_wave); X(syn_detune); X(syn_sub); X(syn_fenv); X(wv_prev); X(wv_next); X(wv_name); X(fxp_1); X(fxp_2); X(fx_look);
    X(at_depth);
    X(env_view); X(vib_view); X(flt_view); X(wave_view);
    I_look[0] = idx_of("a_look"); I_look[1] = idx_of("b_look"); I_lbl[0] = idx_of("a_lbl"); I_lbl[1] = idx_of("b_lbl");
    X(br_cat); X(br_preset); X(br_none);
    X(preset); X(p_name); X(p_prev); X(p_next); X(b_head); X(b_page); X(pg_prev); X(pg_next);
#undef X
    for (int c = 0; c <= NBCAT; c++) { char k[16]; snprintf(k, sizeof k, "cat_%d", c + 1); I_catk[c] = idx_of(k);
        snprintf(k, sizeof k, "cpick_%d", c + 1); I_cpk[c] = idx_of(k); }
    I_cat13 = idx_of("cat_13"); I_cat14 = idx_of("cat_14"); I_br_star = idx_of("br_star"); I_star1 = idx_of("star_1"); I_stpick = idx_of("stpick"); I_ftpick = idx_of("ftpick"); I_br_filter = idx_of("br_filter"); for (int k = 0; k < NFAV; k++) { char fk[12]; snprintf(fk, sizeof fk, "fav_%d", k); I_fav[k] = idx_of(fk); }
    I_cat1 = I_catk[0]; I_row1 = idx_of("row_1"); I_cpick1 = idx_of("cpick_1"); I_rpick1 = idx_of("rpick_1");
    I_rowb1 = idx_of("rowb_1"); I_rowc1 = idx_of("rowc_1"); I_catb1 = idx_of("catb_1"); I_catb2 = idx_of("catb_2");
    for (int k = 0; k < NPRESET_KEYS; k++) PRESET_IDX[k] = idx_of(PRESET_KEYS[k]);
    static const char *CATKEY[NCATS] = {"", "voices", "winds", "brass", "strings", "bells", "synth", "air", "keys", "mallets", "pads", "world"};
    for (int sl = 0; sl < 2; sl++) {
        char k[24];
        const char *pre = sl ? "b" : "a";
        snprintf(k, sizeof k, "%s_cat", pre); I_cat[sl] = idx_of(k);
        I_sel[sl][0] = -1;
        for (int c = 1; c < NCATS; c++) { snprintf(k, sizeof k, "%s_%s", pre, CATKEY[c]); I_sel[sl][c] = idx_of(k); }
        snprintf(k, sizeof k, "%s_sound", pre); I_sound[sl] = idx_of(k);
        snprintf(k, sizeof k, "%s_oct", pre); I_oct[sl] = idx_of(k);
        snprintf(k, sizeof k, "%s_k1", pre); I_k1[sl] = idx_of(k);
        snprintf(k, sizeof k, "%s_k2", pre); I_k2[sl] = idx_of(k);
        snprintf(k, sizeof k, "%s_k3", pre); I_k3[sl] = idx_of(k);
        snprintf(k, sizeof k, "%s_level", pre); I_level[sl] = idx_of(k);
    }
    for (int i = 0; i <= 256; i++) HANN[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / 256.0f);
    g_idx_done = 1;
}

/* per sound: which engine plays it, the instrument within that engine, and a level so sounds at the same Level
 * knob come out about equally loud */
static const int SOUND_LAYER[NSOUNDS] = {-1, L_CHOIR, L_VOWELS, L_WINDS, L_WINDS, L_WINDS, L_WINDS, L_WINDS,
    L_WINDS, L_WINDS, L_WINDS, L_STRINGS, L_STRINGS, L_BELLS, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED,
    L_SYNTH, L_SYNTH, L_SYNTH, L_SYNTH, L_SCAPE, L_TEXTURE, L_WINDS,
    L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_SAMPLED,
    L_SYNTH, L_SYNTH, L_SYNTH, L_BELLS, L_STRINGS,
    L_SAMPLED, L_SAMPLED, L_WINDS, L_SAMPLED, L_SAMPLED, L_SAMPLED,
    L_WINDS, L_WINDS, L_WINDS, L_WINDS, L_WINDS, L_WINDS, L_WINDS, L_SAMPLED, L_SAMPLED, L_SAMPLED, L_WINDS};
/* winds: 0 flute 1 ocarina 2 sax 3 clarinet 4 oboe 5 horn 6 mute trumpet 7 trombone; strings: 0 sustain 1 tremolo;
 * sampled: 0 tubular 1 vibes 2 bowed vibes 3 glass 4 piano 5 e-piano 6 harp 7 glockenspiel 8 hand chimes 9 kalimba
 * 10 marimba (all struck but 2 and 3); synth: 0 pad 1 lead 2 brass */
#define STRUCK(i) ((i) < 2 || ((i) >= 4 && (i) != 20))   /* 20: the pipe organ sustains */
static const int SOUND_INST[NSOUNDS] = {0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 0, 0, 1, 2, 3, 0, 1, 2, 3, 0, 0, 8,
    4, 5, 6, 7, 8, 9, 10, 11, 12,
    0, 3, 4, 3, 0,
    13, 14, 9, 15, 16, 17,
    10, 11, 12, 13, 14, 15, 16, 18, 20, 19, 17};   /* winds 10 bassoon .. 16 double bass, 17 didgeridoo; sampled 18 harpsichord, 19 hand bells, 20 organ */   /* 0.8.3: sampled 13 guitar, 14 sitar, 15 balafon, 16 frame drum, 17 gong; winds 9 shehnai */   /* winds 8 = harmonica; sampled 11 mbira, 12 dan tranh; Pads: synth 0, dark 3, breath 4, glass alias of Bells glass (3), sustain alias of Strings (0) */
static const float SOUND_GAIN[NSOUNDS] = {0, 0.98f, 1.79f, 1.40f, 1.25f, 0.92f, 0.61f, 0.97f, 0.56f, 0.92f, 0.34f,
    1.53f, 1.46f, 2.57f, 1.15f, 0.73f, 2.48f, 1.09f, 1.19f, 1.17f, 0.94f, 1.0f, 2.09f, 2.54f, 0.7f,
    1.64f, 1.38f, 0.86f, 0.64f, 1.03f, 2.02f, 0.64f, 1.1f, 1.1f,   /* mbira, dan tranh: 0.4 left them ~15 dB under the other mallets (0.8.3 re-measure, chord peaks under 0 dBFS) */
    1.19f, 1.0f, 1.0f, 1.75f, 1.53f,
    1.46f, 0.95f, 1.06f, 0.7f, 1.5f, 1.69f,
    0.68f, 2.0f, 2.2f, 0.8f, 0.28f, 0.56f, 0.31f, 1.33f, 1.43f, 2.7f, 1.2f};   /* bassoon .. didgeridoo: measured offline, 4-note
                                               * chords near the flute, horn and piano (about -21 dB RMS), chord peaks under 0 dBFS */   /* 0.8.3 guitar, sitar, shehnai, balafon, frame drum, gong: measured offline (4-note chords
                                               * near the piano and harp, chord peaks kept under 0 dBFS); to re-check by ear */   /* pad glass raised: it measured 4 dB under the other pads */   /* measured: 4-note chords level; 0.8.3 harmonica 0.7, mbira and dan tranh 0.4: matched to the flute's single-note peak (about -21 dBFS), to re-check by ear */

static int sync_ix(float v, int n);
static void read_slots(oxz_t *s) {
    for (int i = 0; i < 2; i++) {
        slot_t *x = &s->slot[i];
        int cat = (int)(s->val[I_cat[i]] + 0.5f);
        if (cat < 0 || cat >= NCATS) cat = 0;
        int snd = S_OFF;
        if (cat > 0) {
            int sel = (int)(s->val[I_sel[i][cat]] + 0.5f);
            if (sel < 0) sel = 0;
            if (sel >= CAT_COUNT[cat]) sel = CAT_COUNT[cat] - 1;
            snd = CAT_SOUNDS[cat][sel];
        }
        if ((int)(s->val[I_sound[i]] + 0.5f) != snd) {   /* the derived Sound the skin's labels follow */
            s->val[I_sound[i]] = (float)snd;
            s->rev++;
        }
        int th = (int)(s->val[I_theme] + 0.5f);
        if (th < 0 || th >= NTHEME) th = 0;
        float look = (float)(th * NCATS + cat), lbl = (float)(th * NSOUNDS + snd);   /* the skin's when= / picture keys */
        if (s->val[I_look[i]] != look || s->val[I_lbl[i]] != lbl) { s->val[I_look[i]] = look; s->val[I_lbl[i]] = lbl; s->rev++; }
        x->type = snd;
        x->layer = SOUND_LAYER[snd];
        x->inst = SOUND_INST[snd];
        x->oct = (int)(s->val[I_oct[i]] + 0.5f) - 2;
        x->k1 = s->val[I_k1[i]] * 0.01f; x->k2 = s->val[I_k2[i]] * 0.01f; x->k3 = s->val[I_k3[i]] * 0.01f;
        x->gain = SOUND_GAIN[snd] * s->val[I_level[i]] * 0.01f;
    }
    int th = (int)(s->val[I_theme] + 0.5f);   /* the FX tab's when= key: theme x page (FX 1 | FX 2) */
    if (th < 0 || th >= NTHEME) th = 0;
    float fl = (float)(th * 2 + (s->fx_page ? 1 : 0));
    if (I_fx_look >= 0 && s->val[I_fx_look] != fl) { s->val[I_fx_look] = fl; s->rev++; }
    /* FX 2's pictures (filmstrip meters): Decay x Sustain in 6 x 6 steps, Depth x Rate in 5 x 5, the Wave */
#define Q(v, n) ((int)((v) * 0.01f * ((n) - 1) + 0.5f))
    float views[4] = {(float)(Q(s->val[I_env_decay], 6) * 6 + Q(s->val[I_env_sustain], 6)),
                      (float)(Q(s->val[I_vib_depth], 5) * 5 + Q(s->val[I_vib_rate], 5)),
                      (float)(Q(s->val[I_flt_lfo], 5) * 5 + Q(s->val[I_flt_rate], 5)), (float)sync_ix(s->val[I_syn_wave], NWAVE)};
#undef Q
    int vi[4] = {I_env_view, I_vib_view, I_flt_view, I_wave_view};
    for (int k = 0; k < 4; k++) if (vi[k] >= 0 && s->val[vi[k]] != views[k]) { s->val[vi[k]] = views[k]; s->rev++; }
}

/* what the three knobs mean for each sound, for MPC's parameter names (the skin's labels match) */
static const char *KNOB_NAMES[NSOUNDS][3] = {   /* every sound: a name for each knob (the skin's labels match) */
    {"Knob 1", "Knob 2", "Knob 3"},
    {"Vowel", "Spread", "Attack"},
    {"Morph", "Formant", "Attack"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Ensemble", "Swell", "Tone"},
    {"Ensemble", "Swell", "Tone"},
    {"Strike", "Decay", "Shimmer"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Swell", "Shimmer", "Tone"},
    {"Swell", "Shimmer", "Tone"},
    {"Cutoff", "Shape", "Chorus"},
    {"Cutoff", "Glide", "Chorus"},
    {"Cutoff", "Bloom", "Chorus"},
    {"Cutoff", "Swell", "Chorus"},
    {"Density", "Drift", "Width"},
    {"Grain", "Pitch", "Smear"},
    {"Vibrato", "Breath", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Cutoff", "Shape", "Chorus"},
    {"Cutoff", "Swell", "Chorus"},
    {"Cutoff", "Breath", "Chorus"},
    {"Swell", "Shimmer", "Tone"},
    {"Ensemble", "Swell", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Vibrato", "Breath", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Swell", "Shimmer", "Tone"},
    {"Decay", "Shimmer", "Tone"},
    {"Vibrato", "Breath", "Tone"}};

/* ---------- presets and the BROWSE page ---------- */
static double wall_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec / 1e9;
}
#define TAP_S 0.25
#define QUIET_S 2.0
/* Tempo sync (0.7.6). Delay: Free (the Time knob) or a note value. Motion: Free or one sway per 4 bars ... 1/4 note,
 * locked to the song position while the host plays (so it lands the same on every pass). Vibrato stays free. */
#define NDSYNC 9
static const char *DSYNC_NAME[NDSYNC] = {"FREE", "1/16", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2"};
static const double DSYNC_BEATS[NDSYNC] = {0, 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1, 1.5, 2};
#define NMSYNC 6
static const char *MSYNC_NAME[NMSYNC] = {"FREE", "4 BARS", "2 BARS", "1 BAR", "1/2 BAR", "1/4"};
static const double MSYNC_BEATS[NMSYNC] = {0, 16, 8, 4, 2, 1};
/* the sequencer: its patterns and step lengths (in beats) */
#define NSEQ 8
static const char *SEQ_NAME[NSEQ] = {"OFF", "UP", "DOWN", "UP-DOWN", "RANDOM", "CHORD", "PULSE", "BROKEN"};
#define NSRATE 6
static const char *SRATE_NAME[NSRATE] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const double SRATE_BEATS[NSRATE] = {1, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125};
static int sync_ix(float v, int n) { int i = (int)(v + 0.5f); return i < 0 ? 0 : i >= n ? n - 1 : i; }
static double tempo(const oxz_t *s) { return s->bpm > 1 ? s->bpm : 120.0; }
static void song_pos(void *inst, double ppq, double bpm, int playing, int frames) {
    oxz_t *s = inst;
    (void)frames;
    if (s->playing && !playing) s->stop_req = 1;   /* the host's Stop: let go of every note (done on the audio side) */
    s->bpm = bpm; s->ppq = ppq; s->playing = playing;
}
/* the synced Motion phase for this block, in cycles; -1 when Motion is free */
static double motion_phase(oxz_t *s, int frames) {
    int m = sync_ix(s->val[I_mo_sync], NMSYNC);
    if (!m) return -1;
    double beats = MSYNC_BEATS[m];
    if (s->playing && s->ppq >= 0) s->mph = s->ppq / beats;                       /* locked to the bar */
    else s->mph += frames / SR * tempo(s) / 60.0 / beats;                          /* stopped: same speed, free */
    s->mph -= floor(s->mph);
    return s->mph;
}

/* the category rows and their pads: one index each (cat_9 / cpick_9 on came later, so they are not next to cat_8) */
static int cat_row(int i) { for (int c = 0; c <= NBCAT; c++) if (I_catk[c] == i) return c; return -1; }
static int cat_pad(int i) { for (int c = 0; c <= NBCAT; c++) if (I_cpk[c] == i) return c; return -1; }
static int is_cat_pad(int i) { return cat_pad(i) >= 0; }
static int is_row_pad(int i) { return i >= I_rpick1 && i < I_rpick1 + ROWKEYS; }
static int is_pad(int i) { return is_cat_pad(i) || is_row_pad(i) || (i >= 0 && (i == I_stpick || i == I_ftpick)); }
static int is_ui(int i) {   /* the browser's own controls and texts: never part of a sound, never saved */
    return i == I_sq_prev || i == I_sq_next || i == I_sq_name || i == I_sr_prev || i == I_sr_next || i == I_sr_name ||
           i == I_hd_prev || i == I_hd_next || i == I_hd_name || i == I_wv_prev || i == I_wv_next || i == I_wv_name ||
           i == I_fxp_1 || i == I_fxp_2 || i == I_fx_look || i == I_env_view || i == I_vib_view || i == I_flt_view || i == I_wave_view ||
           i == I_th_prev || i == I_th_next || i == I_th_name || i == I_ds_prev || i == I_ds_next || i == I_ds_name ||
           i == I_ms_prev || i == I_ms_next || i == I_ms_name || i == I_look[0] || i == I_look[1] || i == I_lbl[0] ||
           i == I_lbl[1] || i == I_p_name || i == I_p_prev || i == I_p_next || i == I_b_head || i == I_b_page || i == I_pg_prev ||
           i == I_pg_next || i == I_br_cat || i == I_br_preset || i == I_br_none || i == I_br_star || i == I_br_filter || i == I_cat13 || i == I_cat14 || i == I_star1 || cat_row(i) >= 0 || (i >= I_row1 && i < I_row1 + ROWKEYS) || is_pad(i) ||
           (I_rowb1 >= 0 && i >= I_rowb1 && i < I_rowb1 + ROWKEYS) || (I_rowc1 >= 0 && i >= I_rowc1 && i < I_rowc1 + ROWKEYS) ||
           i == I_catb1 || i == I_catb2;
}
static int cur_preset(const oxz_t *s) {
    int p = (int)(s->val[I_preset] + 0.5f);
    return p < 0 ? 0 : p >= NPRESET ? NPRESET - 1 : p;
}
/* the presets the list holds, in order: every one (ALL), or one category's */
static int starred(const oxz_t *s, int p) {   /* the star of preset p: its bit in the starred set */
    int w = p / FAV_BITS, b = p % FAV_BITS;
    if (w < 0 || w >= NFAV || I_fav[w] < 0) return 0;
    return ((int)(s->val[I_fav[w]] + 0.5f) >> b) & 1;
}
/* Stars belong to the MPC, not to one project (as in Sonix): every OxZygen shares one list, kept in
 * <plugin folder>/user/favorites.txt (one preset name a line; the release declares user/ as user data, so an upgrade
 * keeps it). The fav_N parameters mirror the list into each project; a project saved before the shared list adds its
 * stars to it once (no favorites.txt yet), after that the list wins. */
static pthread_mutex_t g_fav_mx = PTHREAD_MUTEX_INITIALIZER;
static unsigned char g_fav[NPRESET];
static int g_fav_loaded, g_fav_migrate;
static volatile int g_fav_gen = 1;                /* bumped on every change, so open instances refresh */
static char g_fav_path[1100];

static void fav_save_locked(void) {
    char tmp[1110], dir[1100];
    snprintf(tmp, sizeof tmp, "%s.new", g_fav_path);
    snprintf(dir, sizeof dir, "%s", g_fav_path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = 0; mkdir(dir, 0755); }   /* user/ on first use */
    FILE *f = fopen(tmp, "w");
    if (!f) return;                                /* a read-only place: the list still lives in memory and projects */
    int ok = 1;
    for (int i = 0; i < NPRESET; i++) if (g_fav[i] && fprintf(f, "%s\n", PRESET_NAME[i]) < 0) ok = 0;
    if (fclose(f) != 0) ok = 0;
    if (ok) rename(tmp, g_fav_path); else remove(tmp);
}
static void fav_load(const char *data_dir) {
    pthread_mutex_lock(&g_fav_mx);
    if (!g_fav_loaded) {
        g_fav_loaded = 1;
        snprintf(g_fav_path, sizeof g_fav_path, "%s/../user/favorites.txt", data_dir ? data_dir : ".");
        FILE *f = fopen(g_fav_path, "r");
        char line[160];
        while (f && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            for (int i = 0; i < NPRESET; i++) if (!strcasecmp(line, PRESET_NAME[i])) g_fav[i] = 1;
        }
        g_fav_migrate = f == NULL;
        if (f) fclose(f);
        g_fav_gen++;
    }
    pthread_mutex_unlock(&g_fav_mx);
}
static void fav_mirror(oxz_t *s) {   /* the shared list -> this instance's fav_N */
    for (int w = 0; w < NFAV; w++) {
        if (I_fav[w] < 0) continue;
        int v = 0;
        for (int b = 0; b < FAV_BITS && w * FAV_BITS + b < NPRESET; b++) if (g_fav[w * FAV_BITS + b]) v |= 1 << b;
        s->val[I_fav[w]] = (float)v;
    }
    s->fav_gen = g_fav_gen;
}
static void fav_project(oxz_t *s) {   /* a project's fav_N arrived: its stars join the list only before there is a file */
    pthread_mutex_lock(&g_fav_mx);
    int changed = 0;
    for (int p = 0; g_fav_migrate && p < NPRESET; p++)
        if (starred(s, p) && !g_fav[p]) { g_fav[p] = 1; changed = 1; }
    if (changed) { fav_save_locked(); g_fav_gen++; }
    pthread_mutex_unlock(&g_fav_mx);
    fav_mirror(s);
}
static void set_starred(oxz_t *s, int p, int on) {
    if (p < 0 || p >= NPRESET) return;
    pthread_mutex_lock(&g_fav_mx);
    g_fav_migrate = 0;                             /* the list is the user's own from here on */
    if (g_fav[p] != (on != 0)) { g_fav[p] = on != 0; fav_save_locked(); g_fav_gen++; }
    pthread_mutex_unlock(&g_fav_mx);
    fav_mirror(s);
}
/* the presets the list holds, in order: every one (ALL) or one category's; with the filter on, only the starred ones */
static int members(const oxz_t *s, int *out) {
    int n = 0;
    for (int i = 0; i < NPRESET; i++)
        if ((s->view == 0 || PRESET_CAT[i] + 1 == s->view) && (!s->val[I_br_filter] || starred(s, i))) out[n++] = i;   /* the filter keeps the starred ones, where they are */
    return n;
}
static int pages(int n) { return n > 0 ? (n + ROWS - 1) / ROWS : 1; }
/* the list shows the current preset: its category (unless ALL is listed) and the page it is on */
static void sync_browse(oxz_t *s);
static void follow(oxz_t *s) {
    int cur = cur_preset(s);
    if (s->view < 0) s->view = PRESET_CAT[cur] + 1;                       /* just opened or restored: its category */
    if (s->view != 0 && PRESET_CAT[cur] + 1 != s->view) s->view = PRESET_CAT[cur] + 1;   /* Init (no category): ALL */
    s->val[I_br_star] = (float)starred(s, cur);   /* the star shows whether the loaded preset is starred */
    int m[NPRESET], n = members(s, m);
    s->page = 0;
    for (int k = 0; k < n; k++) if (m[k] == cur) s->page = k / ROWS;
    sync_browse(s);
}
/* 0.8.3: settings that belong to the instance, not the sound: a preset load leaves them where they are */
static void apply_preset(oxz_t *s, int pr) {
    if (pr < 0) pr = 0;
    if (pr >= NPRESET) pr = NPRESET - 1;
    float keep_master = s->val[I_master], keep_a4 = s->val[I_a4];
    for (int k = 0; k < NPRESET_KEYS; k++)
        if (PRESET_IDX[k] >= 0 && PRESET_VAL[pr][k] == PRESET_VAL[pr][k]) s->val[PRESET_IDX[k]] = PRESET_VAL[pr][k];
    s->val[I_master] = keep_master;   /* master level and A4 Tune are global */
    s->val[I_a4] = keep_a4;
    s->val[I_preset] = (float)pr;
    follow(s);
    s->rev++;
}
/* the preset a restored sound is, when a project from before the browser has no "preset" saved: an exact match */
static int match_preset(const oxz_t *s) {
    for (int pr = 0; pr < NPRESET; pr++) {
        int k = 0;
        for (; k < NPRESET_KEYS; k++) {
            int i = PRESET_IDX[k];
            if (i >= 0 && PRESET_VAL[pr][k] == PRESET_VAL[pr][k] && fabsf(s->val[i] - PRESET_VAL[pr][k]) > 0.0015f) break;
        }
        if (k == NPRESET_KEYS) return pr;
    }
    return 0;
}
/* prev / next: the next preset in the listed category (all of them under ALL), wrapping inside it */
static void step_preset(oxz_t *s, int dir) {
    int m[NPRESET], n = members(s, m), cur = cur_preset(s), at = -1;
    if (!n) return;
    for (int k = 0; k < n; k++) if (m[k] == cur) at = k;
    int k = at < 0 ? (dir > 0 ? 0 : n - 1) : ((at + dir) % n + n) % n;
    if (m[k] != cur) apply_preset(s, m[k]);
}
/* BROWSE's Q-Link group, as in the Odin 2 port: BANK steps ALL and the 11 banks (0 = ALL, 1 = VOICES .. 11 = KEYS) and
 * PRESET the presets of the shown bank, each a whole-number list the wrapper steps one value per qlink_ticks Q-Link or data
 * wheel clicks. In a bank PRESET is the place in its list (0 .. the biggest bank's size) and stops on the last preset. ALL
 * lists every preset, more than that range holds, so there PRESET rests at the middle (ALL_REST) and each step moves one
 * preset along the whole list from the loaded one. The engine keeps both on what the browser shows (a tap on a bank or a
 * row moves them too), and a preset loads only when the pick differs from the loaded one, so a project putting the saved
 * positions back loads nothing. */
#define ALL_REST 14
static void sync_browse(oxz_t *s) {
    int m[NPRESET], n, cur = cur_preset(s), at = 0;
    if (s->view < 0) s->view = 0;
    n = members(s, m);
    for (int k = 0; k < n; k++) if (m[k] == cur) at = k;
    s->val[I_br_cat] = (float)s->view;
    s->val[I_br_preset] = (float)(s->view == 0 ? ALL_REST : at > (int)PARAMS[I_br_preset].max ? (int)PARAMS[I_br_preset].max : at);
}
static void set_view(oxz_t *s, int v) {
    s->view = v;
    int m[NPRESET], n = members(s, m), cur = cur_preset(s);
    s->page = 0;
    for (int k = 0; k < n; k++) if (m[k] == cur) s->page = k / ROWS;
}
static void browse_set(oxz_t *s, int i, float x) {
    int want = (int)(x + 0.5f);
    if (i == I_br_cat) {
        want = want < 0 ? 0 : want > NBCAT ? NBCAT : want;
        if (want != s->view) set_view(s, want);
    } else {
        int m[NPRESET], n = members(s, m), cur = cur_preset(s), at = -1;
        if (!n) return;
        for (int k = 0; k < n; k++) if (m[k] == cur) at = k;
        int to;
        if (s->view == 0) {                                  /* ALL: a step along the whole list from the loaded preset */
            int d = want - ALL_REST;
            to = (at < 0 ? 0 : at) + (d > 0 ? 1 : d < 0 ? -1 : 0);
        } else {
            to = at < 0 ? 0 : want;                          /* another bank's preset is loaded: the first turn picks this one's first */
        }
        if (to < 0) to = 0;
        if (to > n - 1) to = n - 1;                          /* the list's last preset: hold there */
        if (m[to] != cur) { apply_preset(s, m[to]); return; }   /* apply_preset syncs and redraws */
    }
    sync_browse(s);
    s->rev++;
}
static void step_page(oxz_t *s, int dir) {
    int m[NPRESET], np = pages(members(s, m));
    s->page = ((s->page + dir) % np + np) % np;
    s->rev++;
}
/* the preset on row r (0-based) of the page shown, or -1 */
static int row_preset(const oxz_t *s, int r) {
    int m[NPRESET], n = members(s, m), k = s->page * ROWS + r;
    return r >= 0 && r < ROWS && k < n ? m[k] : -1;
}
/* A pad rests at 0.5; a tap on MPC's screen flips its button, so it arrives as 0 or 1, and MPC sends the value back
 * once more after it redraws (within TAP_S). Wall clock, not the render clock: it stands still with the transport stopped. */
static void pad(oxz_t *s, int i, float x) {
    s->val[i] = 0.5f;
    if (x > 0.0f && x < 1.0f) return;                       /* back at rest (or a project putting 0.5 back) */
    double now = wall_s();
    if (now < s->quiet_until || (s->tap_t[i] > 0 && now - s->tap_t[i] < TAP_S)) return;
    s->tap_t[i] = now;
    if (i == I_ftpick) {   /* the filter: only the starred presets (ALL if this bank has none), or back where the list was */
        if (s->val[I_br_filter] < 0.5f) {
            int m[NPRESET];
            s->pre_view = s->view; s->pre_page = s->page;
            s->val[I_br_filter] = 1.0f;
            set_view(s, s->view != 0 && !members(s, m) ? 0 : s->view);
        } else {
            int m[NPRESET], np;
            s->val[I_br_filter] = 0.0f;
            s->view = s->pre_view < 0 ? 0 : s->pre_view > NBCAT ? NBCAT : s->pre_view;
            np = pages(members(s, m));
            s->page = s->pre_page < 0 ? 0 : s->pre_page >= np ? np - 1 : s->pre_page;
        }
        sync_browse(s);
        s->rev++;
        return;
    }
    if (i == I_stpick) {   /* the star: the loaded preset in or out of the starred set; its tile lights from star_1_on */
        int cp = cur_preset(s), on = !starred(s, cp);
        set_starred(s, cp, on);
        s->val[I_br_star] = (float)on;
        s->rev++;
        return;
    }
    if (is_cat_pad(i)) {
        s->view = cat_pad(i);
        int m[NPRESET], n = members(s, m), cur = cur_preset(s);
        s->page = 0;
        for (int k = 0; k < n; k++) if (m[k] == cur) s->page = k / ROWS;
        sync_browse(s);
    } else {
        int pr = row_preset(s, i - I_rpick1);
        if (pr >= 0 && pr != cur_preset(s)) { apply_preset(s, pr); return; }
    }
    s->rev++;
}
static void upper(char *b) { for (; *b; b++) if (*b >= 'a' && *b <= 'z') *b -= 32; }
/* the browser's texts and lit rows */
static int ui_text(oxz_t *s, int i, int on, char *b, int n) {
    int cur = cur_preset(s), len;
    if (i == I_p_name) { const char *sp = strchr(PRESET_NAME[cur], ' ');   /* PLAYER: the name without its bank tag, so it fits */
        len = snprintf(b, n, "%s", cur > 0 && sp ? sp + 1 : PRESET_NAME[cur]); }
    else if (i == I_ds_name) len = snprintf(b, n, "%s", DSYNC_NAME[sync_ix(s->val[I_dl_sync], NDSYNC)]);
    else if (i == I_ms_name) len = snprintf(b, n, "%s", MSYNC_NAME[sync_ix(s->val[I_mo_sync], NMSYNC)]);
    else if (i == I_sq_name) len = snprintf(b, n, "%s", SEQ_NAME[sync_ix(s->val[I_seq], NSEQ)]);
    else if (i == I_sr_name) len = snprintf(b, n, "%s", SRATE_NAME[sync_ix(s->val[I_seq_rate], NSRATE)]);
    else if (i == I_hd_name) len = snprintf(b, n, "%s", s->val[I_seq_hold] > 0.5f ? "ON" : "OFF");
    else if (i == I_wv_name) len = snprintf(b, n, "%s", WAVE_NAME[sync_ix(s->val[I_syn_wave], NWAVE)]);
    else if (i == I_th_name) { int t = (int)(s->val[I_theme] + 0.5f); len = snprintf(b, n, "%s", THEME_NAME[t < 0 || t >= NTHEME ? 0 : t]); }
    else if (i == I_b_head) {
        int m[NPRESET];
        len = snprintf(b, n, "%s   %d PRESETS", BCAT_NAME[s->view], members(s, m));
    } else if (i == I_b_page) {
        int m[NPRESET];
        len = snprintf(b, n, "PAGE %d/%d", s->page + 1, pages(members(s, m)));
    } else if (i == I_star1) {   /* the star's tile: no text; lit while the loaded preset is starred (as a bank tile lights) */
        if (on) return snprintf(b, n, "%d", starred(s, cur));
        return snprintf(b, n, " ");
    } else if (cat_row(i) >= 0) {
        if (on) return snprintf(b, n, "%d", cat_row(i) == s->view);
        len = snprintf(b, n, "%s", cat_row(i) >= 14 ? " " : BCAT_NAME[cat_row(i)]);   /* SEQUENCES, SOUNDSCAPES: catb_1/2 */
    } else if (i == I_catb1 || i == I_catb2) {   /* the two long bank names, on their own smaller text (26 / 24 px) */
        len = snprintf(b, n, "%s", BCAT_NAME[i == I_catb1 ? 14 : 15]);
    } else if ((i >= I_row1 && i < I_row1 + ROWKEYS) || (I_rowb1 >= 0 && i >= I_rowb1 && i < I_rowb1 + ROWKEYS) ||
               (I_rowc1 >= 0 && i >= I_rowc1 && i < I_rowc1 + ROWKEYS)) {
        /* three text layers on each row (28 / 27 / 26 px): a name shows on the biggest it fits (PRESET_FIT), blank on the others */
        int layer = i >= I_row1 && i < I_row1 + ROWKEYS ? 0 : i >= I_rowb1 && i < I_rowb1 + ROWKEYS ? 1 : 2;
        int r = i - (layer == 0 ? I_row1 : layer == 1 ? I_rowb1 : I_rowc1);
        int pr = row_preset(s, r);
        if (on) return layer == 0 ? snprintf(b, n, "%d", pr >= 0 && pr == cur) : 0;
        if (pr < 0 || PRESET_FIT[pr] != layer) return snprintf(b, n, " ");
        const char *nm = PRESET_NAME[pr], *sp = strchr(nm, ' ');
        len = snprintf(b, n, "%s", PRESET_CAT[pr] >= 0 && sp ? sp + 1 : nm);   /* no bank tag: tagged names do not fit a row */
    } else return 0;
    if (len > 0) upper(b);
    return len;
}

static void *create(const char *data_dir) {
    init_idx();
    oxz_t *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->seq_last = -1;
    s->rv = calloc(1, sizeof *s->rv);
    s->ch[0] = calloc(1, sizeof(chorus_t));
    s->ch[1] = calloc(1, sizeof(chorus_t));
    s->dly_l = calloc(DLY_MAX, sizeof(float));
    s->dly_r = calloc(DLY_MAX, sizeof(float));
    for (int i = 0; i < NPARAMS; i++)   /* params.h keeps defaults normalized 0..1; set_param() gets real units */
        s->val[i] = PARAMS[i].nopts ? floorf(PARAMS[i].def * (PARAMS[i].nopts - 1) + 0.5f)
                                    : PARAMS[i].min + PARAMS[i].def * (PARAMS[i].max - PARAMS[i].min);
    s->noise = 0x9e3779b9u;
    s->sub_target = -1;
    s->quiet_until = wall_s() + QUIET_S;      /* MPC puts a project's values back right after it opens the plugin */
    s->view = -1;
    fav_load(data_dir);
    fav_mirror(s);
    follow(s);
    read_slots(s);
    pthread_mutex_lock(&g_lock);
    if (g_refs++ == 0) {
        snprintf(g_dir, sizeof g_dir, "%s", data_dir ? data_dir : "samples");
        __atomic_store_n(&g_bank, (bank_t *)NULL, __ATOMIC_RELEASE);
        g_loader_started = pthread_create(&g_loader, NULL, loader, NULL) == 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

static void destroy(void *inst) {
    oxz_t *s = inst;
    pthread_mutex_lock(&g_lock);
    if (--g_refs == 0) {
        if (g_loader_started) pthread_join(g_loader, NULL);
        g_loader_started = 0;
        bank_free(__atomic_load_n(&g_bank, __ATOMIC_ACQUIRE));
        __atomic_store_n(&g_bank, (bank_t *)NULL, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_lock);
    free(s->rv); free(s->ch[0]); free(s->ch[1]); free(s->dly_l); free(s->dly_r);
    free(s);
}

/* per-slot polyphony: a full slot reuses its own quietest released voice (else its oldest) instead of
 * growing, which keeps long release tails from piling up on the MPC's CPU */
static voice_t *alloc_voice(oxz_t *s, int slot, int layer) {
    voice_t *best = NULL;
    int cap = layer == L_BELLS || layer == L_SAMPLED ? 14 : layer == L_SCAPE || layer == L_TEXTURE ? 8 : 12, count = 0;
    for (int k = 0; k < MAXV; k++) count += s->v[k].active && s->v[k].slot == slot;
    if (count >= cap) {
        for (int k = 0; k < MAXV; k++) {
            voice_t *v = &s->v[k];
            if (!v->active || v->slot != slot) continue;
            int rel = !v->held && !v->pedal, brel = best && !best->held && !best->pedal;
            if (!best || (rel && !brel) || (rel == brel && (rel ? v->env < best->env : v->age < best->age))) best = v;
        }
        return best;
    }
    for (int k = 0; k < MAXV; k++) if (!s->v[k].active) return &s->v[k];
    for (int k = 0; k < MAXV; k++)      /* steal: the quietest released voice, else the oldest */
        if (!s->v[k].held && !s->v[k].pedal && (!best || s->v[k].env < best->env)) best = &s->v[k];
    if (best) return best;
    for (int k = 0; k < MAXV; k++) if (!best || s->v[k].age < best->age) best = &s->v[k];
    return best;
}

/* velocity -> gain: 18 dB from softest to hardest, about -2 dB at velocity 100 (the old curve spanned ~7 dB) */
static float vel_gain(float vel) { return 1.3f * powf(10.0f, -0.9f * (1.0f - vel)); }   /* times oxz_t.vel_extra */

static float attack_mult(oxz_t *s) { return powf(4.0f, 2.0f * P(attack) - 1.0f); }   /* 0.25x .. 4x, 1x at 50 */

static float attack_secs(float knob, float breath) {   /* knob 0..1 -> 5 ms .. 2.5 s, scaled by Breath */
    return (0.005f + 2.5f * knob * knob) * (0.45f + 1.1f * breath);   /* breath is fixed at 0.5 now */
}

static void add_src(voice_t *v, const zone_t *z, int note, float g, float pan, float detune_cents) {
    if (!z || v->nsrc >= MAXSRC || g <= 0.0001f) return;
    src_t *x = &v->s[v->nsrc++];
    x->z = z;
    x->i = 0; x->fr = 0.0f;
    x->inc_base = g_tune * exp2f((note - z->pitch + detune_cents / 100.0f) / 12.0f);
    x->g = g;
    float a = (pan + 1.0f) * 0.25f * (float)M_PI;   /* equal-power pan, -1..1 */
    x->gl = cosf(a); x->gr = sinf(a);
}

/* which singers cover a note (the nearest one stretches when none does) */
static int singers_for(const bank_t *b, float note, float gs[3]) {
    int n = 0;
    for (int sg = 0; sg < 3; sg++) { gs[sg] = (note >= b->lo[sg] - 4 && note <= b->hi[sg] + 4); n += gs[sg] > 0; }
    if (!n) { gs[note < b->lo[2] ? 2 : 0] = 1.0f; n = 1; }
    return n;
}

static void choir_sources(oxz_t *s, const bank_t *b, voice_t *v) {
    const slot_t *sl = &s->slot[v->slot];
    float vow = sl->k1 * 2.0f;                   /* 0 ah, 1 oh, 2 ih */
    int va = vow < 1.0f ? 0 : 1;
    float w = vow - va, wa = cosf(w * (float)M_PI / 2), wb = sinf(w * (float)M_PI / 2);
    float spread = sl->k2;
    static const float PAN[3] = {-0.45f, 0.45f, 0.0f}, DET[3] = {-7.0f, 6.0f, -2.0f};
    float gs[3];
    float norm = 1.0f / sqrtf((float)singers_for(b, v->note, gs));
    for (int sg = 0; sg < 3; sg++) {
        if (!gs[sg]) continue;
        int ga = sg * 3 + va, gb = sg * 3 + va + 1;
        if (!b->g[gb].n) gb = ga;                  /* Mirko has no ih: hold his oh */
        float det = DET[sg] * spread * 2.0f;
        add_src(v, nearest(b, ga, v->note), v->note, wa * norm, PAN[sg] * spread * 1.6f, det);
        add_src(v, nearest(b, gb, v->note), v->note, wb * norm, PAN[sg] * spread * 1.6f, det);
    }
}

/* a soft/loud pair crossfaded by velocity */
static void pair_sources(const bank_t *b, voice_t *v, int gp, int gf, float loud) {
    add_src(v, nearest(b, gp, v->note), v->note, cosf(loud * (float)M_PI / 2), 0, 0);
    add_src(v, nearest(b, gf, v->note), v->note, sinf(loud * (float)M_PI / 2), 0, 0);
}

static void winds_sources(oxz_t *s, const bank_t *b, voice_t *v) {
    int inst = v->inst;                            /* 0 flute 1 ocarina 2 sax 3 clarinet 4 oboe 5 horn 6 mute trumpet 7 trombone */
    float vib = s->slot[v->slot].k1, loud = fminf(1.0f, fmaxf(0.0f, (v->vel - 0.3f) / 0.55f));
    float rec_vib = fminf(1.0f, fmaxf(0.0f, (vib - 0.35f) * 2.5f));   /* recorded vibrato fades in above ~35% */
    if (inst == 0) {
        float plain = cosf(rec_vib * (float)M_PI / 2);
        add_src(v, nearest(b, G_FL_P, v->note), v->note, plain * cosf(loud * (float)M_PI / 2), 0, 0);
        add_src(v, nearest(b, G_FL_F, v->note), v->note, plain * sinf(loud * (float)M_PI / 2), 0, 0);
        add_src(v, nearest(b, G_FL_VIB, v->note), v->note, sinf(rec_vib * (float)M_PI / 2), 0, 0);
    } else if (inst == 1) {
        add_src(v, nearest(b, G_OC_STD, v->note), v->note, cosf(rec_vib * (float)M_PI / 2), 0, 0);
        add_src(v, nearest(b, G_OC_VIB, v->note), v->note, sinf(rec_vib * (float)M_PI / 2), 0, 0);
    } else if (inst == 4) {                        /* oboe: like the flute, with a recorded-vibrato layer */
        float plain = cosf(rec_vib * (float)M_PI / 2);
        add_src(v, nearest(b, G_OB_P, v->note), v->note, plain * cosf(loud * (float)M_PI / 2), 0, 0);
        add_src(v, nearest(b, G_OB_F, v->note), v->note, plain * sinf(loud * (float)M_PI / 2), 0, 0);
        add_src(v, nearest(b, G_OB_VIB, v->note), v->note, sinf(rec_vib * (float)M_PI / 2), 0, 0);
    } else if (inst == 8) {                        /* harmonica: one sustained take per note (breath and velocity shape it) */
        add_src(v, nearest(b, G_HARM, v->note), v->note, 1.0f, 0, 0);
    } else if (inst == 9) {                        /* shehnai: one sustained take per note, like the harmonica */
        add_src(v, nearest(b, G_SHANAI, v->note), v->note, 1.0f, 0, 0);
    } else if (inst >= 10) {                       /* 0.8.3: bassoon, piccolo, recorder, tenor sax, tuba, fiddle, double bass, didgeridoo */
        static const int G1[8] = {G_BSN_P, G_PICC, G_REC, G_TSX_P, G_TUBA_P, G_FID_P, G_DB_P, G_DIDG};
        static const int PAIR[8] = {1, 0, 0, 1, 1, 1, 1, 0};   /* soft and loud takes, crossfaded by velocity */
        int k = inst - 10 < 8 ? inst - 10 : 0;
        if (PAIR[k]) pair_sources(b, v, G1[k], G1[k] + 1, loud);
        else add_src(v, nearest(b, G1[k], v->note), v->note, 1.0f, 0, 0);
    } else {
        static const int GP[8] = {0, 0, G_SAX_P, G_CL_P, 0, G_HORN_P, G_MTR_P, G_TBN_P};
        pair_sources(b, v, GP[inst], GP[inst] + 1, loud);
    }
}

/* strings: violins, violas and cellos, each on the notes its section covers (like the choir's singers);
 * Ensemble spreads them across the stereo field (violins left, cellos right) and detunes them a little */
static void strings_sources(oxz_t *s, const bank_t *b, voice_t *v) {
    const slot_t *sl = &s->slot[v->slot];
    int g0 = v->inst ? G_TRM_VLN : G_STR_VLN;
    static const float PAN[3] = {-0.55f, 0.0f, 0.55f}, DET[3] = {5.0f, -3.0f, -6.0f};
    float ens = sl->k1, gs[3];
    int n = 0;
    for (int k = 0; k < 3; k++) {
        gs[k] = v->note >= b->glo[g0 + k] - 3 && v->note <= b->ghi[g0 + k] + 3;
        n += gs[k] > 0;
    }
    if (!n) { gs[v->note > b->ghi[g0] ? 0 : 2] = 1; n = 1; }
    for (int k = 0; k < 3; k++)
        if (gs[k]) add_src(v, nearest(b, g0 + k, v->note), v->note, 1.0f / sqrtf((float)n), PAN[k] * ens * 1.5f, DET[k] * ens * 1.6f);
}

/* tubular bells and vibes (struck, soft/loud by velocity), bowed vibes and glass (sustained) */
static void sampled_sources(oxz_t *s, const bank_t *b, voice_t *v) {
    (void)s;
    float loud = fminf(1.0f, fmaxf(0.0f, (v->vel - 0.3f) / 0.55f));
    switch (v->inst) {
    case 0: pair_sources(b, v, G_TUB_P, G_TUB_F, loud); break;
    case 1: pair_sources(b, v, G_VIB_P, G_VIB_F, loud); break;
    case 2: add_src(v, nearest(b, G_BVIB, v->note), v->note, 1.0f, 0, 0); break;
    case 3: add_src(v, nearest(b, G_GLASS, v->note), v->note, 1.0f, 0, 0); break;
    case 4: add_src(v, nearest(b, G_PNO, v->note), v->note, 1.0f, 0, 0); break;      /* one layer: Tone and velocity shape it */
    case 5: add_src(v, nearest(b, G_EP, v->note), v->note, 1.0f, 0, 0); break;
    case 6: add_src(v, nearest(b, G_HARP, v->note), v->note, 1.0f, 0, 0); break;
    case 7: pair_sources(b, v, G_GLK_P, G_GLK_F, loud); break;
    case 8: add_src(v, nearest(b, G_CHIME, v->note), v->note, 1.0f, 0, 0); break;
    case 9: add_src(v, nearest(b, G_KAL, v->note), v->note, 1.0f, 0, 0); break;
    case 10: pair_sources(b, v, G_MAR_P, G_MAR_F, loud); break;
    case 11: add_src(v, nearest(b, G_MBIRA, v->note), v->note, 1.0f, 0, 0); break;   /* struck: one take per note */
    case 12: add_src(v, nearest(b, G_DANT, v->note), v->note, 1.0f, 0, 0); break;
    case 13: add_src(v, nearest(b, G_GTR, v->note), v->note, 1.0f, 0, 0); break;     /* 0.8.3: steel-string guitar */
    case 14: add_src(v, nearest(b, G_SITAR, v->note), v->note, 1.0f, 0, 0); break;
    case 15: pair_sources(b, v, G_BALA_P, G_BALA_F, loud); break;
    case 16: add_src(v, nearest(b, G_FDRUM, v->note), v->note, 1.0f, 0, 0); break;   /* one hit, played across the keys */
    case 17: add_src(v, nearest(b, G_GONG, v->note), v->note, 1.0f, 0, 0); break;
    case 18: add_src(v, nearest(b, G_HPSI, v->note), v->note, 1.0f, 0, 0); break;
    case 19: add_src(v, nearest(b, G_HBELL, v->note), v->note, 1.0f, 0, 0); break;
    case 20: add_src(v, nearest(b, G_ORGAN, v->note), v->note, 1.0f, 0, 0); break;
    default: pair_sources(b, v, G_MAR_P, G_MAR_F, loud); break;
    }
}

/* bells: minor-third church-bell partials (hum, prime, tierce, quint, nominal and above) */
static const float BELL_RATIO[NP] = {0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f};
static const float BELL_AMP[NP] = {0.45f, 1.0f, 0.62f, 0.38f, 0.75f, 0.28f, 0.22f, 0.16f};

static void bells_start(oxz_t *s, voice_t *v) {
    const slot_t *sl = &s->slot[v->slot];
    float strike = sl->k1 * (0.6f + 0.6f * v->vel);
    float t60 = 0.6f + 11.0f * sl->k2 * sl->k2;
    float f0 = note_hz((float)v->note);
    for (int k = 0; k < NP; k++) {
        float f = f0 * BELL_RATIO[k];
        if (f > 0.45f * SR) { v->pa[k] = 0; continue; }
        float bright = k < 2 ? 1.0f : 0.25f + 1.1f * strike;           /* Strike brings out the upper partials */
        v->pa[k] = BELL_AMP[k] * bright;
        float tk = t60 / powf(BELL_RATIO[k] / 0.5f, 0.55f);           /* higher partials die sooner */
        v->pdec[k] = expf(-6.9078f / (tk * SR));                       /* -60 dB over tk */
        v->pc[k] = 1.0f; v->ps[k] = 0.0f;
        v->beat[k] = frand(&v->seed) * 6.2831853f;
    }
    v->click = 0.35f * strike;
}

static void note_on(oxz_t *s, int key, float vel) {
    const bank_t *b = __atomic_load_n(&g_bank, __ATOMIC_ACQUIRE);
    s->energy = fminf(1.0f, s->energy + 0.35f + 0.4f * vel);
    /* Velocity: 0 = every hit full, 50 = as designed, 100 = soft hits a further 12 dB down */
    float vsens = P(velocity);
    s->vel_extra = vsens > 0.5f ? powf(10.0f, -0.6f * (2.0f * vsens - 1.0f) * (1.0f - vel)) : 1.0f;
    vel = 1.0f - (1.0f - vel) * fminf(1.0f, 2.0f * vsens);
    read_slots(s);
    float am = attack_mult(s), br = 0.5f;   /* timing no longer follows Breath (0.5 = its old default) */
    for (int si = 0; si < 2; si++) {
        const slot_t *sl = &s->slot[si];
        if (sl->type == S_OFF || sl->gain < 0.001f) continue;
        int layer = sl->layer;
        int needs_bank = layer != L_BELLS && layer != L_VOWELS && layer != L_SYNTH;
        if (needs_bank && (!b || !b->ok)) continue;
        int note = key + 12 * sl->oct;
        if (note < 12 || note > 120) continue;
        if (layer == L_SYNTH && sl->inst == 1) {   /* the lead is mono: a held lead glides to the new note */
            voice_t *mono = NULL;
            for (int k = 0; k < MAXV; k++)
                if (s->v[k].active && s->v[k].slot == si && s->v[k].layer == L_SYNTH && s->v[k].inst == 1) mono = &s->v[k];
            if (mono && (mono->held || mono->pedal)) {
                mono->key = key; mono->note = note; mono->held = 1; mono->vel = vel; mono->vg = vel_gain(vel) * s->vel_extra;
                continue;
            }
        }
        voice_t *v = alloc_voice(s, si, layer);
        memset(v, 0, sizeof *v);
        v->active = 1; v->held = 1; v->key = key; v->note = note; v->slot = si; v->inst = sl->inst; v->layer = layer;
        v->vel = vel; v->vg = vel_gain(vel) * s->vel_extra; v->age = ++s->clock;
        v->seed = 0x2545F491u ^ (s->clock * 2654435761u) ^ (unsigned)(note * 7919);
        rnd(&v->seed);
        v->drift = frand(&v->seed) * 6.2831853f;
        v->pan = nrand(&v->seed);
        v->ds = 1.0f;
        v->press = v->prs = 0.0f;
        float secs;
        switch (layer) {
        case L_CHOIR:  secs = attack_secs(sl->k3, br); choir_sources(s, b, v); break;
        case L_WINDS:  secs = 0.012f + 0.2f * br * br + 0.04f * sl->k2; winds_sources(s, b, v); break;
        case L_VOWELS: secs = attack_secs(sl->k3, br); v->ph[0] = frand(&v->seed); v->ph[1] = frand(&v->seed);
                       /* a short Attack sings a "d" first (doo, dah, dee): stronger with lower Attack and harder hits */
                       v->cons = sl->k3 < 0.25f ? (1.0f - sl->k3 / 0.25f) * (0.55f + 0.45f * v->vel) : 0.0f;
                       v->bhp = v->blp = v->blp2 = 0.0f;
                       if (v->cons > 0.0f) secs = 0.004f;
                       break;
        case L_BELLS:  secs = 0.0f; bells_start(s, v); break;     /* struck: full at once */
        case L_SCAPE:  secs = 0.5f + 1.5f * br;
                       v->gust_ph = frand(&v->seed) * 6.2831853f;
                       for (int k = 0; k < 3; k++) v->wdrift[k] = frand(&v->seed) * 6.2831853f;
                       break;
        case L_STRINGS: secs = 0.03f + 2.2f * sl->k2 * sl->k2; strings_sources(s, b, v); break;   /* Swell */
        case L_SAMPLED: secs = STRUCK(v->inst) ? 0.0f : 0.05f + 2.5f * sl->k1 * sl->k1; sampled_sources(s, b, v); break;
        case L_SYNTH:   secs = v->inst == 0 ? 0.25f + 1.2f * br : (v->inst == 3 || v->inst == 4) ? 0.6f + 2.0f * br : v->inst == 1 ? 0.004f : 0.05f + 0.1f * br;
                        v->glide = (float)note; v->sph[0] = frand(&v->seed); v->sph[1] = frand(&v->seed);
                        v->pwm_ph = frand(&v->seed); v->fenv = 1.0f;
                        break;
        default:       secs = 0.05f + 1.2f * br * br; break;
        }
        v->att = secs <= 0.0f ? 1.0f : 1.0f / (SR * secs * am);
        if (layer != L_BELLS && layer != L_WINDS && layer != L_SAMPLED && layer != L_SYNTH)
            v->att *= 0.6f + 0.8f * vel;            /* harder: the swell speaks sooner */
    }
}

static void note_off(oxz_t *s, int key) {
    for (int k = 0; k < MAXV; k++) {
        voice_t *v = &s->v[k];
        if (!v->active || !v->held || v->key != key) continue;
        if (v->layer == L_SYNTH && v->inst == 1) {   /* mono lead: fall back to the newest key still held */
            int back = -1;
            for (int n = 0; n < 128; n++)
                if (n != key && s->keys[n] == 1 && (back < 0 || s->key_time[n] > s->key_time[back])) back = n;
            if (back >= 0) { v->key = back; v->note = back + 12 * s->slot[v->slot].oct; continue; }
        }
        v->held = 0;
        v->pedal = s->pedal_down;
    }
}

static int lowest_key(oxz_t *s) {
    for (int n = 0; n < 128; n++) if (s->keys[n]) return n;
    return -1;
}

static void midi(void *inst, const uint8_t *m, int n) {
    oxz_t *s = inst;
    set_tune(s->val[I_a4]);
    if (n < 2) return;
    int st = m[0] & 0xF0;
    if (st == 0xE0 && n >= 3) { s->bend = (((m[2] << 7) | m[1]) - 8192) / 8192.0f * 2.0f; return; }
    if (st == 0xD0) { s->chan_press = m[1] / 127.0f; return; }   /* pad pressure, the whole channel */
    if (n < 3) return;
    if (st == 0xA0) {   /* pad pressure, one note (MPC's pads: Poly) */
        for (int k = 0; k < MAXV; k++) if (s->v[k].active && s->v[k].held && s->v[k].note == m[1]) s->v[k].press = m[2] / 127.0f;
        return;
    }
    if (st == 0x90 && m[2] > 0) {
        int was = lowest_key(s);
        s->keys[m[1]] = 1;
        s->kvel[m[1]] = m[2] / 127.0f;
        s->key_time[m[1]] = ++s->clock;
        if (!sync_ix(s->val[I_seq], NSEQ)) note_on(s, m[1], m[2] / 127.0f);   /* sequencer on: the pattern plays it */
        int low = lowest_key(s);
        if (low != was || was < 0) {                 /* the sub follows the lowest held note, dropping in */
            s->sub_target = low;
            s->sub_glide = (float)(was < 0 ? low + P(sb_drop) * 12.0f : (s->sub_note > 0 ? s->sub_note : low));
            if (was < 0) s->sub_ph = 0.0f;
        }
    } else if (st == 0x80 || st == 0x90) {
        if (!s->pedal_down) s->keys[m[1]] = 0; else s->keys[m[1]] = 2;   /* 2: held by the pedal */
        if (!sync_ix(s->val[I_seq], NSEQ)) note_off(s, m[1]);
        int low = lowest_key(s);
        if (low >= 0) s->sub_target = low;
    } else if (st == 0xB0) {
        if (m[1] == 1) s->modwheel = m[2] / 127.0f;
        else if (m[1] == 64) {
            s->pedal_down = m[2] >= 64;
            if (!s->pedal_down) {
                for (int k = 0; k < MAXV; k++) s->v[k].pedal = 0;
                for (int k = 0; k < 128; k++) if (s->keys[k] == 2) s->keys[k] = 0;
            }
        } else if (m[1] == 120 || m[1] == 123) {
            for (int k = 0; k < MAXV; k++) { s->v[k].held = 0; s->v[k].pedal = 0; if (m[1] == 120) s->v[k].active = 0; }
            memset(s->keys, 0, sizeof s->keys);
        }
    }
}

static void set_param(void *inst, const char *key, const char *val) {
    oxz_t *s = inst;
    if (!strcmp(key, "state")) {           /* "key=value;..." from get_param("state") */
        char buf[64];
        int has_preset = 0;
        const char *p = val;
        while (*p) {
            const char *e = strchr(p, ';');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            if (len < sizeof buf) {
                memcpy(buf, p, len); buf[len] = 0;
                char *eq = strchr(buf, '=');
                if (eq) {
                    *eq = 0;
                    int i = idx_of(buf);
                    if (!strcmp(buf, "preset")) has_preset = 1;
                    if (i >= 0 && i != I_orb && !is_ui(i)) s->val[i] = (float)atof(eq + 1);   /* the preset's index: no apply */
                }
            }
            if (!e) break;
            p = e + 1;
        }
        if (!has_preset) s->val[I_preset] = (float)match_preset(s);   /* a project saved before the browser */
        fav_project(s);
        s->quiet_until = wall_s() + QUIET_S;
        s->view = -1;
        follow(s);
        s->rev++;
        return;
    }
    int i = idx_of(key);
    if (i < 0) return;
    float x = (float)atof(val);
    if (x != x) return;
    for (int w = 0; w < NFAV; w++) if (i == I_fav[w]) { s->val[i] = x; fav_project(s); sync_browse(s); s->rev++; return; }
    if (i == I_orb) { s->energy = fminf(1.0f, s->energy + 0.6f); s->rev++; return; }   /* a tap on the orb */
    if (i == I_preset) { int pr = (int)(x + 0.5f); if (pr != cur_preset(s)) apply_preset(s, pr); return; }
    if (is_pad(i)) { pad(s, i, x); return; }
    if (i == I_br_cat || i == I_br_preset) { browse_set(s, i, x); return; }
    if (i == I_br_none) { s->val[i] = 0; return; }
    /* The star and the filter are MPC toggle switches, and one tap on a drawn button reaches us as two flips 30 to 140 ms apart
     * (1 then 0, or 0 then 1; mpc-vst-plugins docs/NOTES.md, Live III). So a tap toggles once: the first value that differs from
     * the current state acts, the rest of the tap (300 ms) is ignored, and a value equal to the state (the host's echo of what we
     * reported) changes nothing. display_rev then reports the state, so the button shows it whatever the host's switch ended on. */
    if (i == I_br_filter || i == I_br_star) {
        int is_f = i == I_br_filter, cp = cur_preset(s);
        int state = is_f ? s->val[I_br_filter] > 0.5f : starred(s, cp);
        double now = wall_s();
        if ((x > 0.5f) == state || now - s->tap_t[i] < 0.3) return;
        s->tap_t[i] = now;
        if (!is_f) {                         /* the loaded preset in or out of the starred set */
            set_starred(s, cp, !state);
            s->val[I_br_star] = (float)!state;
        } else if (!state) {                 /* filter on: only the starred presets, where they are */
            s->pre_view = s->view; s->pre_page = s->page;
            s->val[I_br_filter] = 1.0f;
            int m[NPRESET];
            set_view(s, s->view != 0 && !members(s, m) ? 0 : s->view);   /* no stars in this bank: ALL, so the starred ones show */
            sync_browse(s);
        } else {                             /* filter off: back to the bank and page the list was on */
            int m[NPRESET], np;
            s->val[I_br_filter] = 0.0f;
            s->view = s->pre_view < 0 ? 0 : s->pre_view > NBCAT ? NBCAT : s->pre_view;
            np = pages(members(s, m));
            s->page = s->pre_page < 0 ? 0 : s->pre_page >= np ? np - 1 : s->pre_page;
            sync_browse(s);
        }
        s->rev++;
        return;
    }   /* BROWSE's empty Q-Link slots: a turn there does nothing */
    if (i == I_p_prev || i == I_p_next || i == I_pg_prev || i == I_pg_next || i == I_th_prev || i == I_th_next ||
        i == I_ds_prev || i == I_ds_next || i == I_ms_prev || i == I_ms_next ||
        i == I_sq_prev || i == I_sq_next || i == I_sr_prev || i == I_sr_next ||
        i == I_hd_prev || i == I_hd_next || i == I_wv_prev || i == I_wv_next || i == I_fxp_1 || i == I_fxp_2) {
        s->val[i] = x;
        if (x < 0.5f) return;                  /* the release (the wrapper debounces the press) */
        if (i == I_hd_prev || i == I_hd_next) { s->val[I_seq_hold] = s->val[I_seq_hold] > 0.5f ? 0.0f : 1.0f; s->rev++; return; }   /* Hold: off / on */
        if (i == I_wv_prev || i == I_wv_next) {   /* the synth's Wave */
            s->val[I_syn_wave] = (float)((sync_ix(s->val[I_syn_wave], NWAVE) + (i == I_wv_next ? 1 : -1) + NWAVE) % NWAVE);
            s->rev++;
            return;
        }
        if (i == I_fxp_1 || i == I_fxp_2) { s->fx_page = i == I_fxp_2; read_slots(s); s->rev++; return; }   /* FX 1 | FX 2 */
        if (i == I_sq_prev || i == I_sq_next || i == I_sr_prev || i == I_sr_next) {   /* the sequencer's pickers on PLAYER */
            int q = i == I_sq_prev || i == I_sq_next, k = q ? I_seq : I_seq_rate, n = q ? NSEQ : NSRATE;
            int up = i == I_sq_next || i == I_sr_next;
            s->val[k] = (float)((sync_ix(s->val[k], n) + (up ? 1 : -1) + n) % n);
            s->rev++;
            return;
        }
        if (i == I_ds_prev || i == I_ds_next || i == I_ms_prev || i == I_ms_next) {   /* the Sync pickers on FX */
            int d = i == I_ds_prev || i == I_ds_next, k = d ? I_dl_sync : I_mo_sync, n = d ? NDSYNC : NMSYNC;
            int up = i == I_ds_next || i == I_ms_next;
            s->val[k] = (float)((sync_ix(s->val[k], n) + (up ? 1 : -1) + n) % n);
            s->rev++;
        } else if (i == I_th_prev || i == I_th_next) {
            int t = ((int)(s->val[I_theme] + 0.5f) + (i == I_th_next ? 1 : -1) + NTHEME) % NTHEME;
            s->val[I_theme] = (float)t;
            read_slots(s);
            s->rev++;
        } else if (i == I_p_prev || i == I_p_next) step_preset(s, i == I_p_next ? 1 : -1);
        else step_page(s, i == I_pg_next ? 1 : -1);
        return;
    }
    if (is_ui(i)) return;                      /* the texts are the engine's */
    s->val[i] = x;
    if (i == I_theme || i == I_cat[0] || i == I_cat[1]) read_slots(s);   /* the looks follow at once */
}

static int get_param(void *inst, const char *key, char *b, int n) {
    oxz_t *s = inst;
    if (!strcmp(key, "display_rev")) return snprintf(b, n, "%u", s->rev);
    if (!strncmp(key, "preset_category:", 16)) {   /* its BROWSE category, for the Sounds browser's folders (tools/xpl_presets.sh) */
        int p = atoi(key + 16);
        return p >= 0 && p < NPRESET && PRESET_CAT[p] >= 0 && PRESET_CAT[p] < NBCAT ? snprintf(b, n, "%s", BCAT_NAME[PRESET_CAT[p] + 1]) : 0;
    }
    if (!strcmp(key, "state")) {
        int len = 0;
        for (int i = 0; i < NPARAMS && len < n - 32; i++)
            if (i != I_orb && !is_ui(i)) len += snprintf(b + len, n - len, "%s=%g;", PARAMS[i].key, s->val[i]);
        return len;
    }
    if (!strcmp(key, "br_cat_display")) return snprintf(b, n, "%s", BCAT_NAME[s->view < 0 ? 0 : s->view]);
    {   /* FX 2 / SEQ knobs in real units ("dynamic_display"): seconds, percent, or STOCK at the knob's middle */
        size_t L = strlen(key);
        if (L > 8 && !strcmp(key + L - 8, "_display")) {
            char k[48];
            snprintf(k, sizeof k, "%.*s", (int)(L - 8), key);
            int i = idx_of(k);
            if (i >= 0) {
                float v = s->val[i], x = v * 0.01f;
                if (i == I_env_decay) { float sec = 0.05f * powf(200.0f, x); return snprintf(b, n, sec < 1.0f ? "%.2f S" : "%.1f S", sec); }
                if (i == I_env_sustain || i == I_seq_gate || i == I_seq_swing || i == I_seq_accent) return snprintf(b, n, "%d%%", (int)lroundf(v));
                if (i == I_at_depth) return v < 0.5f ? snprintf(b, n, "OFF") : snprintf(b, n, "%d%%", (int)lroundf(v));
                if (i == I_vib_rate || i == I_flt_rate) return snprintf(b, n, "%d%%", (int)lroundf(100.0f * powf(4.0f, 2.0f * x - 1.0f)));
                if (i == I_flt_res) return snprintf(b, n, "%d%%", (int)lroundf(100.0f * powf(3.0f, 2.0f * x - 1.0f)));
                if (i == I_vib_depth || i == I_flt_lfo || i == I_syn_detune || i == I_syn_sub || i == I_syn_fenv)
                    return fabsf(v - 50.0f) < 0.5f ? snprintf(b, n, "STOCK") : v < 0.5f ? snprintf(b, n, "OFF") : snprintf(b, n, "%+d%%", (int)lroundf((v - 50.0f) * 2.0f));
            }
        }
    }
    if (!strcmp(key, "br_preset_display")) {   /* the preset, without its category tag */
        const char *nm = PRESET_NAME[cur_preset(s)], *sp = strchr(nm, ' ');
        return snprintf(b, n, "%s", sp ? sp + 1 : nm);
    }
    size_t kl = strlen(key);
    if (kl > 5 && !strcmp(key + kl - 5, "_name") && (key[0] == 'a' || key[0] == 'b') && key[1] == '_' && key[2] == 'k') {
        int sl = key[0] == 'b', k = key[3] - '1';            /* "a_k2_name" -> slot A, knob 2 */
        read_slots(s);
        int t = s->slot[sl].type;
        if (k < 0 || k > 2 || t < 0 || t >= NSOUNDS) return 0;
        return snprintf(b, n, "%s %s", sl ? "B" : "A", KNOB_NAMES[t][k]);
    }
    if (kl > 3 && !strcmp(key + kl - 3, "_on")) {   /* "row_3_on": is that row lit */
        char k2[32];
        if (kl - 3 >= sizeof k2) return 0;
        memcpy(k2, key, kl - 3); k2[kl - 3] = 0;
        int j = idx_of(k2);
        return j >= 0 ? ui_text(s, j, 1, b, n) : 0;
    }
    int i = idx_of(key);
    if (i < 0) return 0;
    if (i == I_orb) return snprintf(b, n, "%d", s->orb_frame);
    if (is_ui(i) && !is_pad(i) && PARAMS[i].string_display) return ui_text(s, i, 0, b, n);
    if (is_pad(i)) return snprintf(b, n, "%g", s->val[i]);   /* at rest: 0.5, not rounded to 1 */
    if (i == I_br_cat || i == I_br_preset) return snprintf(b, n, "%d", (int)(s->val[i] + 0.5f));
    if (PARAMS[i].nopts) {
        int o = (int)(s->val[i] + 0.5f);
        if (o < 0) o = 0;
        if (o >= PARAMS[i].nopts) o = PARAMS[i].nopts - 1;
        return snprintf(b, n, "%s", PARAMS[i].opts[o]);
    }
    return snprintf(b, n, "%d", (int)(s->val[i] + 0.5f));
}

static inline float hermite(const int16_t *d, int i, float t) {
    float xm = d[i > 0 ? i - 1 : 0], x0 = d[i], x1 = d[i + 1], x2 = d[i + 2];
    float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

/* ---------- per-layer renderers: add one voice's block into L/R ---------- */
static void render_samples(oxz_t *s, voice_t *v, float *L, float *R, int frames, float lg, float pmul, float rel_mul) {
    int choir = v->layer == L_CHOIR, winds = v->layer == L_WINDS, sampled = v->layer == L_SAMPLED;
    int strings = v->layer == L_STRINGS, linear = choir || strings;
    const slot_t *sl = &s->slot[v->slot];
    /* brightness follows velocity: the choir has one recorded dynamic, so harder playing opens a filter on it; the
     * winds keep their Tone knob, scaled by velocity (most for the ocarina, which has no soft/loud recordings) */
    float vb = v->vel;
    /* the choir: a tilt around 1.2 kHz, ~-5 dB up top when soft, ~+6 dB when hard (its energy sits low, so a plain
     * low-pass would change little); the winds: the Tone low-pass, opened by velocity, most for the ocarina */
    float cutoff = choir ? 1200.0f
                 : winds ? (1500.0f + 16000.0f * sl->k3 * sl->k3) * (v->inst == 1 ? 0.25f + 0.75f * powf(vb, 1.5f) : 0.7f + 0.3f * vb)
                 :         (900.0f + 17000.0f * sl->k3 * sl->k3) * (0.45f + 0.55f * powf(vb, 1.2f));   /* strings, sampled: Tone */
    float tone_a = 1.0f - expf(-2.0f * (float)M_PI * cutoff / SR);
    float tilt = 0.4f + 2.1f * powf(vb, 1.5f);     /* highs: x0.4 at velocity 0, x0.77 at 40, x2.5 at 127 */
    /* sampled extras: Shimmer = amplitude tremolo (a vibraphone's motor), Decay = extra damping on struck sounds */
    float shimmer = sampled ? fminf(1.0f, sl->k2 + s->modwheel) : 0.0f;   /* mod wheel adds shimmer */
    float trem_inc = 6.2831853f * (2.0f + 4.5f * shimmer) / SR;
    float damp = (sampled && STRUCK(v->inst) && sl->k1 < 0.97f) ? expf(-1.0f / (SR * (0.15f + 7.0f * sl->k1 * sl->k1))) : 1.0f;
    float breath_amt = winds ? sl->k2 * (0.4f + 0.8f * P(breath)) : P(breath) * P(breath) * 0.5f;   /* choir: Breath alone */
    svfc_t bc = svf_coef(3.0f * note_hz((float)v->note), 1.4f);
    for (int q = 0; q < v->nsrc; q++) v->s[q].inc = v->s[q].inc_base * pmul;
    for (int f = 0; f < frames; f++) {
        if (v->held || v->pedal) { v->env += v->att; if (v->env > 1.0f) v->env = 1.0f; }
        else v->env *= rel_mul;
        v->env *= damp;
        float l = 0, r = 0;
        for (int q = 0; q < v->nsrc; q++) {
            src_t *x = &v->s[q];
            if (x->done) continue;
            const zone_t *z = x->z;
            const int16_t *d = z->pcm + x->i;
            /* choir and string zones sit close together, so the shift is small: linear is enough there */
            float smp = (linear ? d[0] + (d[1] - d[0]) * x->fr : hermite(z->pcm, x->i, x->fr)) * x->g;
            l += smp * x->gl; r += smp * x->gr;
            x->fr += x->inc;
            if (x->fr >= 1.0f) { int k = (int)x->fr; x->i += k; x->fr -= (float)k; }
            if (x->i >= z->le - 2) {
                if (z->oneshot) { x->done = 1; x->i = z->le - 2; }   /* struck: rang out */
                else if (x->i >= z->le) x->i -= (z->le - z->ls);
            }
        }
        if (shimmer > 0.001f) {
            v->trem_ph += trem_inc; if (v->trem_ph > 6.2831853f) v->trem_ph -= 6.2831853f;
            float tr = 1.0f - shimmer * shimmer * 0.55f * (1.0f - cosf(v->trem_ph));   /* gentle at 50, deep at 100 */
            l *= tr; r *= tr;
        }
        float a = v->env * v->vg * lg * (1.0f / 32768.0f);
        l *= a; r *= a;
        if (winds || choir) {    /* breath: band-passed noise around the note, strongest at the onset */
            float nz = nrand(&s->noise);
            float tr = 1.0f + 2.5f * expf(-v->t * 9.0f);
            float br = svf_bp(&v->breath, &bc, nz) * breath_amt * 0.06f * tr * v->env * lg;
            l += br; r += br;
        }
        v->tone_l += tone_a * (l - v->tone_l); v->tone_r += tone_a * (r - v->tone_r);
        if (choir) { l = v->tone_l + (l - v->tone_l) * tilt; r = v->tone_r + (r - v->tone_r) * tilt; }
        else { l = v->tone_l; r = v->tone_r; }
        L[f] += l; R[f] += r;
    }
}

/* vowels: formant frequencies (Hz), levels (dB) and bandwidths for u, o, a, e, i (an alto voice) */
static const float VF[5][4] = {{325, 700, 2530, 3500}, {450, 800, 2830, 3500}, {800, 1150, 2800, 3500},
                               {400, 1600, 2700, 3300}, {350, 1700, 2700, 3700}};
static const float VA[5][4] = {{0, -12, -30, -40}, {0, -9, -16, -28}, {0, -4, -20, -36}, {0, -24, -30, -35}, {0, -20, -30, -36}};
static const float VB[5][4] = {{50, 60, 170, 180}, {70, 80, 100, 130}, {80, 90, 120, 130}, {60, 80, 120, 150}, {50, 100, 120, 150}};

static void render_vowels(oxz_t *s, voice_t *v, float *L, float *R, int frames, float lg, float pmul, float rel_mul) {
    float dt = frames / SR, motion = P(motion);
    const slot_t *sl = &s->slot[v->slot];
    if (sync_ix(s->val[I_mo_sync], NMSYNC)) v->drift = 6.2831853f * (float)s->mph;   /* synced: the sway follows the bar */
    else v->drift += dt * (0.15f + 0.35f * motion);
    float morph = sl->k1 * 4.0f + sinf(v->drift) * (0.15f + 0.6f * motion);   /* Motion sways the vowel */
    if (morph < 0) morph = 0;
    if (morph > 3.999f) morph = 3.999f;
    int a = (int)morph;
    float w = morph - a;
    float scale = 0.72f + 0.62f * sl->k2;                    /* Formant: larger to smaller voice */
    svfc_t c[4];
    float amp[4];
    static const float DLOC[4] = {220, 1750, 2700, 3600};          /* where the tongue tip puts the formants on "d" */
    float tb = v->t - dt;                                           /* time since note-on at this block's start */
    float glide = v->cons * expf(-fmaxf(0.0f, tb - 0.012f) / 0.028f);
    for (int k = 0; k < 4; k++) {
        float fz = (VF[a][k] + (VF[a + 1][k] - VF[a][k]) * w) * scale;
        fz += (DLOC[k] * scale - fz) * glide;
        float bw = (VB[a][k] + (VB[a + 1][k] - VB[a][k]) * w) * (0.8f + 0.4f * scale);
        float db = VA[a][k] + (VA[a + 1][k] - VA[a][k]) * w;
        c[k] = svf_coef(fz, fz / bw);
        amp[k] = powf(10.0f, db / 20.0f);
    }
    float f0 = note_hz((float)v->note) * pmul;
    float dt0 = f0 / SR, dt1 = f0 * 1.0046f / SR;                    /* two glottal sources, 8 cents apart */
    float glot_a = 1.0f - expf(-2.0f * (float)M_PI * (1100.0f + 3200.0f * v->vel) / SR);   /* harder: brighter voice */
    float asp = 0.05f + 0.12f * P(breath);                           /* breathiness */
    float gl = cosf((v->pan * 0.35f + 1.0f) * 0.25f * (float)M_PI), gr = sinf((v->pan * 0.35f + 1.0f) * 0.25f * (float)M_PI);
    for (int f = 0; f < frames; f++) {
        if (v->held || v->pedal) { v->env += v->att; if (v->env > 1.0f) v->env = 1.0f; }
        else v->env *= rel_mul;
        float x0 = 2.0f * v->ph[0] - 1.0f - polyblep(v->ph[0], dt0);
        float x1 = 2.0f * v->ph[1] - 1.0f - polyblep(v->ph[1], dt1);
        v->ph[0] += dt0; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
        v->ph[1] += dt1; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
        v->glot += glot_a * ((x0 + x1) * 0.5f - v->glot);
        float src = v->glot + nrand(&s->noise) * asp;
        float burst = 0.0f;
        if (v->cons > 0.0f) {
            float tt = tb + f / SR;
            /* closure (voice bar only), release burst at ~12 ms, then the voice opens into the vowel */
            float open = fminf(1.0f, fmaxf(0.0f, (tt - 0.010f) / 0.022f));
            src *= 0.12f + 0.88f * open * open;
            if (tt > 0.010f && tt < 0.040f) {
                float n = nrand(&s->noise);
                v->bhp += 0.35f * (n - v->bhp);                        /* hiss above ~3 kHz ... */
                v->blp += 0.55f * ((n - v->bhp) - v->blp);              /* ... and below ~6 kHz: a "d", not a click */
                v->blp2 += 0.55f * (v->blp - v->blp2);
                burst = v->blp2 * v->cons * 0.55f * expf(-(tt - 0.010f) / 0.007f);
            }
        }
        float y = burst;
        for (int k = 0; k < 4; k++) y += svf_bp(&v->fm[k], &c[k], src) * amp[k];
        y *= v->env * v->vg * lg * 1.75f;
        L[f] += y * gl; R[f] += y * gr;
    }
}

static void render_bells(oxz_t *s, voice_t *v, float *L, float *R, int frames, float lg, float pmul, float rel_mul) {
    float f0 = note_hz((float)v->note) * pmul, dt = frames / SR, shimmer = fminf(1.0f, s->slot[v->slot].k3 + s->modwheel);
    float rot_c[NP], rot_s[NP], dec[NP], beat_amt[NP];
    for (int k = 0; k < NP; k++) {
        float w = 2.0f * (float)M_PI * f0 * BELL_RATIO[k] / SR;
        rot_c[k] = cosf(w); rot_s[k] = sinf(w);
        dec[k] = v->pdec[k] * ((v->held || v->pedal) ? 1.0f : rel_mul);   /* let go: damp toward the release */
        v->beat[k] += dt * 6.2831853f * (0.6f + 2.2f * shimmer) * (0.5f + 0.25f * k);   /* slow beating, faster up high */
        beat_amt[k] = 1.0f - shimmer * 0.45f * (1.0f - cosf(v->beat[k]));
    }
    float gl = cosf((v->pan * 0.5f + 1.0f) * 0.25f * (float)M_PI), gr = sinf((v->pan * 0.5f + 1.0f) * 0.25f * (float)M_PI);
    float total = 0;
    for (int f = 0; f < frames; f++) {
        float y = 0;
        for (int k = 0; k < NP; k++) {
            float c = v->pc[k] * rot_c[k] - v->ps[k] * rot_s[k];
            float sn = v->pc[k] * rot_s[k] + v->ps[k] * rot_c[k];
            v->pc[k] = c * dec[k]; v->ps[k] = sn * dec[k];
            y += v->ps[k] * v->pa[k] * beat_amt[k];
        }
        if (v->click > 0.0005f) { y += nrand(&s->noise) * v->click; v->click *= 0.985f; }   /* mallet */
        y *= v->vg * lg * 0.24f;
        L[f] += y * gl; R[f] += y * gr;
    }
    for (int k = 0; k < NP; k++) total += fabsf(v->pc[k]) * v->pa[k] + fabsf(v->ps[k]) * v->pa[k];
    v->env = total;   /* the voice ends once every partial has died away */
}

/* grains: a Hann-windowed slice of a sample zone */
static void grain_spawn(voice_t *v, const zone_t *z, float target_note, float size_s, float pos_rand, int reverse,
                        float pan, float detune_cents) {
    if (!z) return;
    int slot = -1;
    for (int g = 0; g < NGRAIN; g++) if (!v->gr[g].on) { slot = g; break; }
    if (slot < 0) return;
    grain_t *g = &v->gr[slot];
    float inc = g_tune * exp2f((target_note - z->pitch + detune_cents / 100.0f) / 12.0f);
    float len = size_s * SR;
    float span = len * inc;
    float avail = (float)z->le - 8.0f;
    if (span > avail * 0.8f) { span = avail * 0.8f; len = span / inc; }
    float lo = fminf((float)z->ls, avail - span), hi = avail - span;
    if (hi < lo) hi = lo;
    float start = lo + (hi - lo) * (0.5f + (pos_rand - 0.5f));
    if (start < 2) start = 2;
    g->z = z; g->inc = reverse ? -inc : inc; g->pos = reverse ? start + span : start;
    g->ph = 0.0f; g->dph = 256.0f / fmaxf(16.0f, len);
    float a = (pan + 1.0f) * 0.25f * (float)M_PI;
    g->gl = cosf(a); g->gr = sinf(a);
    g->on = 1;
}

static inline void grains_run(voice_t *v, float *l, float *r) {
    for (int k = 0; k < NGRAIN; k++) {
        grain_t *g = &v->gr[k];
        if (!g->on) continue;
        int i = (int)g->pos;
        float fr = g->pos - i, w = HANN[(int)g->ph];
        const int16_t *d = g->z->pcm + i;
        float x = (d[0] + (d[1] - d[0]) * fr) * w;
        *l += x * g->gl; *r += x * g->gr;
        g->pos += g->inc; g->ph += g->dph;
        if (g->ph >= 256.0f || g->pos < 1.0f || g->pos >= (float)g->z->le) g->on = 0;
    }
}

static const zone_t *choir_zone(const bank_t *b, voice_t *v, float note) {
    float gs[3];
    singers_for(b, note, gs);
    int pick[3], n = 0;
    for (int sg = 0; sg < 3; sg++) if (gs[sg]) pick[n++] = sg;
    int sg = pick[rnd(&v->seed) % n];
    int vow = rnd(&v->seed) % 3;
    if (!b->g[sg * 3 + vow].n) vow = 0;
    return nearest(b, sg * 3 + vow, note);
}

static void render_scape(oxz_t *s, voice_t *v, float *L, float *R, int frames, float lg, float pmul, float rel_mul,
                         const bank_t *b) {
    const slot_t *sl = &s->slot[v->slot];
    float dt = frames / SR, density = sl->k1, drift = fminf(1.0f, sl->k2 + s->modwheel), width = sl->k3;   /* wheel: more wander */
    float note = v->note + 12.0f * log2f(pmul);
    /* pitched wind: three narrow resonances on the note's harmonics, each wandering with Drift */
    svfc_t wc[3];
    float wg[3];
    for (int k = 0; k < 3; k++) {
        v->wdrift[k] += dt * (0.07f + 0.25f * drift) * (1.0f + 0.37f * k);
        float cents = sinf(v->wdrift[k]) * drift * 45.0f;
        float fz = note_hz(note + cents / 100.0f) * (k + 1), q = 26.0f + 30.0f * (1.0f - density);
        wc[k] = svf_coef(fz, q);
        wg[k] = 0.11f * sqrtf(0.5f * SR * q / fz) / (1.0f + 0.6f * k);   /* a narrow band carries little energy: lift it */
    }
    v->gust_ph += dt * (0.08f + 0.25f * drift);
    v->gust = 0.55f + 0.45f * sinf(v->gust_ph) * sinf(v->gust_ph * 0.61f + 1.3f);   /* slow, uneven gusts */
    svfc_t ac = svf_coef(1600.0f + 900.0f * sinf(v->gust_ph * 0.7f), 2.2f);        /* a faint airy band */
    /* granular air: whispers of the choir, on the note, scattered in the stereo field */
    float rate = 2.0f + 22.0f * density;                     /* grains per second */
    int every = (int)(SR / rate);
    for (int f = 0; f < frames; f++) {
        if (v->held || v->pedal) { v->env += v->att; if (v->env > 1.0f) v->env = 1.0f; }
        else v->env *= rel_mul;
        if (--v->next_grain <= 0) {
            v->next_grain = every + (int)(frand(&v->seed) * every);
            grain_spawn(v, choir_zone(b, v, note), note + (rnd(&v->seed) & 1 ? 12.0f : 0.0f), 0.09f + 0.2f * frand(&v->seed),
                        frand(&v->seed), 0, nrand(&v->seed) * width, nrand(&v->seed) * 25.0f * drift);
        }
        float gl = 0, gr = 0;
        grains_run(v, &gl, &gr);
        float nl = nrand(&s->noise), nr = nrand(&s->noise);
        float w0 = svf_bp(&v->wind[0], &wc[0], nl) * wg[0];
        float w1 = svf_bp(&v->wind[1], &wc[1], nr) * wg[1];
        float w2 = svf_bp(&v->wind[2], &wc[2], (nl - nr) * 0.7f) * wg[2];
        float air = svf_bp(&v->airband, &ac, (nl + nr) * 0.5f) * 0.025f * (0.4f + 1.4f * v->vel);   /* harder: breathier */
        float e = v->env * v->gust * lg * v->vg;
        /* Width: the harmonics move apart, the fundamental stays centred */
        float l = (w0 + w1 * (1.0f - width) + w2 * width + air) * e + gl * e * (0.55f / 32768.0f);
        float r = (w0 + w1 * width + w2 * (1.0f - width) + air) * e + gr * e * (0.55f / 32768.0f);
        L[f] += l; R[f] += r;
    }
}

static const float TX_STEPS[8] = {-24, -12, -5, 0, 7, 12, 19, 24};

static void render_texture(oxz_t *s, voice_t *v, float *L, float *R, int frames, float lg, float pmul, float rel_mul,
                           const bank_t *b) {
    const slot_t *sl = &s->slot[v->slot];
    float smear = fminf(1.0f, sl->k3 + s->modwheel);         /* wheel: more smear */
    float size = 0.02f * powf(20.0f, sl->k1);               /* 20 ms .. 400 ms */
    int step = (int)(sl->k2 * 7.0f + 0.5f);
    float note = v->note + TX_STEPS[step] + 12.0f * log2f(pmul);
    float overlap = 1.5f + 3.0f * smear;                    /* grains sounding at once */
    int every = (int)(size * SR / overlap);
    if (every < 64) every = 64;
    for (int f = 0; f < frames; f++) {
        if (v->held || v->pedal) { v->env += v->att; if (v->env > 1.0f) v->env = 1.0f; }
        else v->env *= rel_mul;
        if (--v->next_grain <= 0) {
            v->next_grain = every + (int)(nrand(&v->seed) * every * 0.3f * smear);
            int reverse = frand(&v->seed) < smear * 0.45f;
            grain_spawn(v, choir_zone(b, v, note), note, size * (0.8f + 0.4f * frand(&v->seed)),
                        0.5f + (frand(&v->seed) - 0.5f) * (0.2f + 0.8f * smear), reverse,
                        nrand(&v->seed) * (0.2f + 0.7f * smear), nrand(&v->seed) * 18.0f * smear);
        }
        float gl = 0, gr = 0;
        grains_run(v, &gl, &gr);
        float e = v->env * v->vg * lg * (0.6f / 32768.0f) / sqrtf(overlap * 0.5f);
        L[f] += gl * e; R[f] += gr * e;
    }
}


/* ---------- the Juno-style synth: two oscillators and a sub into a 24 dB low-pass, then the slot's chorus ----------
 * Pad: Cutoff, Shape (saw -> pulse with slow PWM), Chorus. Lead (mono): Cutoff, Glide, Chorus.
 * Brass: Cutoff, Bloom (how far and how slowly the filter opens), Chorus. Velocity opens the filter too. */
static inline float saw_blep(float ph, float dt) { return 2.0f * ph - 1.0f - polyblep(ph, dt); }

static void render_synth(oxz_t *s, voice_t *v, float *bl, float *br, int frames, float lg, float pmul, float rel_mul) {
    const slot_t *sl = &s->slot[v->slot];
    float dt = frames / SR;
    int inst = v->inst;
    /* glide (the lead only) */
    float tau = inst == 1 ? 0.002f + 0.45f * sl->k2 * sl->k2 : 0.0f;
    v->glide = tau > 0.0025f ? v->note + (v->glide - v->note) * expf(-dt / tau) : (float)v->note;
    float f0 = note_hz(v->glide) * pmul;
    float det = (inst == 1 ? 1.0015f : inst == 3 ? 1.011f : inst == 4 ? 1.006f : 1.0048f) - 1.0f;   /* dark pad: wider */
    det *= knob3(P(syn_detune), 1.0f, 4.0f);                                     /* FX 2 Detune: none .. as designed .. x4 */
    float d0 = f0 / SR, d1 = f0 * (1.0f + det) / SR, dsub = f0 * 0.5f / SR;
    /* filter: Cutoff knob, key tracking, velocity, and the filter envelope */
    int padlike = inst == 0 || inst == 3 || inst == 4;   /* the synth pad and the dark drift pad share the pad envelopes */
    float bloom = inst == 2 ? sl->k2 : 0.0f;
    float env_oct = (padlike ? 1.0f : inst == 1 ? 2.2f : 1.5f + 4.0f * bloom) * knob3(P(syn_fenv), 1.0f, 2.5f);   /* FX 2 Filter Env */
    float fatk = inst == 2 ? 0.01f + 0.5f * bloom : padlike ? (inst == 3 ? 0.8f + 3.0f * sl->k2 : 0.6f) : 0.005f;
    float fdec = inst == 2 ? 0.4f + 1.2f * bloom : padlike ? (inst == 3 ? 2.2f : 2.0f) : 0.35f;
    float fsus = inst == 1 ? 0.35f : 0.25f;
    if (v->fstage == 0) { v->fenv += dt / fatk; if (v->fenv >= 1.0f) { v->fenv = 1.0f; v->fstage = 1; } }
    else v->fenv = fsus + (v->fenv - fsus) * expf(-dt / fdec);
    float base = 55.0f * exp2f(fminf(1.0f, sl->k1 + (v->inst != 1 ? s->modwheel * 0.5f : 0.0f)) * 8.5f)   /* wheel opens pad/brass */ * exp2f((v->glide - 60.0f) / 24.0f) * exp2f(v->vel * 1.2f - 0.6f);
    float fc = base * exp2f(env_oct * v->fenv);
    if (inst == 3) fc *= 0.28f * exp2f(1.5f * sinf(v->pwm_ph * 0.55f));   /* dark pad: much lower, and it breathes open and shut (~3 s) */
    svfc_t c = svf_coef(fc, inst == 1 ? 1.6f : inst == 3 ? 1.15f : padlike ? 0.62f : 0.8f);
    /* oscillator mix */
    float shape = inst == 0 ? sl->k2 : inst == 1 ? 0.45f : 0.0f;
    float sub = inst == 3 ? 0.55f : inst == 0 ? 0.3f : inst == 1 ? 0.4f : 0.25f;
    sub = fminf(1.0f, sub * knob3(P(syn_sub), 1.0f, 2.5f));                       /* FX 2 Sub: none .. as designed .. x2.5 */
    v->pwm_ph += dt * 6.2831853f * 0.55f;
    float pwm = inst == 0 ? 1.0f : 0.0f;
    int wave = sync_ix(s->val[I_syn_wave], NWAVE);                                /* FX 2 Wave: as designed, saw, square, PWM */
    if (wave == 1) { shape = 0.0f; pwm = 0.0f; }
    else if (wave == 2) { shape = 1.0f; pwm = 0.0f; }
    else if (wave == 3) { shape = 1.0f; pwm = 1.0f; }
    float pw = 0.5f + 0.38f * sinf(v->pwm_ph) * pwm;
    float amp = v->vg * lg * 0.22f;
    for (int f = 0; f < frames; f++) {
        if (v->held || v->pedal) { v->env += v->att; if (v->env > 1.0f) v->env = 1.0f; }
        else v->env *= rel_mul;
        float sa = saw_blep(v->sph[0], d0);
        float p2 = v->sph[0] + pw; if (p2 >= 1.0f) p2 -= 1.0f;
        float pulse = sa - saw_blep(p2, d0);
        float sb = saw_blep(v->sph[1], d1);
        float sq = v->sph[2] < 0.5f ? 1.0f : -1.0f;
        v->sph[0] += d0; if (v->sph[0] >= 1.0f) v->sph[0] -= 1.0f;
        v->sph[1] += d1; if (v->sph[1] >= 1.0f) v->sph[1] -= 1.0f;
        v->sph[2] += dsub; if (v->sph[2] >= 1.0f) v->sph[2] -= 1.0f;
        float x = (sa * (1.0f - shape) + pulse * shape * 0.7f) + sb * (inst == 1 ? 0.25f : 0.6f) + sq * sub;
        if (inst == 4) x += (0.12f + 0.3f * sl->k2) * saw_blep(v->sph[1], 2.0f * d1) * (0.85f + 0.15f * sinf(v->pwm_ph * 0.5f));   /* breath: the second octave, breathing */
        x = svf_lp(&v->flt[1], &c, svf_lp(&v->flt[0], &c, x));
        x *= v->env * amp;
        bl[f] += x; br[f] += x;
    }
}

/* chorus: a delay swept by a triangle LFO, opposite on the two sides; Chorus knob sets depth, rate and mix */
static void chorus_block(chorus_t *c, float amount, const float *inl, const float *inr, float *L, float *R, int frames) {
    float mix = fminf(1.0f, amount * 1.6f), rate = 0.45f + 0.45f * amount, depth = (1.2f + 3.0f * amount) * 44.1f;
    float base = 3.2f * 44.1f;
    for (int f = 0; f < frames; f++) {
        float x = (inl[f] + inr[f]) * 0.5f;
        c->l[c->w] = x;
        c->ph += rate / SR; if (c->ph >= 1.0f) c->ph -= 1.0f;
        float tri = c->ph < 0.5f ? c->ph * 2.0f : 2.0f - c->ph * 2.0f;
        float wl = rd_frac(c->l, CH_MAX, c->w, base + depth * tri);
        float wr = rd_frac(c->l, CH_MAX, c->w, base + depth * (1.0f - tri));
        if (++c->w == CH_MAX) c->w = 0;
        L[f] += inl[f] * (1.0f - 0.45f * mix) + wl * mix * 0.8f;
        R[f] += inr[f] * (1.0f - 0.45f * mix) + wr * mix * 0.8f;
    }
}

static void reverb_block(oxz_t *s, float *L, float *R, int frames) {
    reverb_t *r = s->rv;
    if (!r) return;
    float size = 0.55f + 1.1f * P(rv_size);                                    /* 0.55 .. 1.65 */
    float rt60 = 0.6f + 13.2f * P(rv_decay) * P(rv_decay);                     /* 0.6 .. 13.8 s */
    float mix = 0.9f * P(rv_mix);
    float damp = 1.0f - expf(-2.0f * (float)M_PI * (2500.0f + 6000.0f * (1.0f - P(dark))) / SR);
    float dl[FDN], g[FDN];
    for (int k = 0; k < FDN; k++) {
        dl[k] = FDN_MS[k] * size * 44.1f;
        g[k] = powf(10.0f, -3.0f * dl[k] / (rt60 * SR));
    }
    const int pre = (int)(0.018f * SR);
    /* the two modulated lines: their offsets move linearly across the block (no trig per sample) */
    float lfo_end = r->lfo + 0.7f / SR * 6.2831853f * frames;
    float m0a = sinf(r->lfo) * 12.0f, m1a = cosf(r->lfo) * 12.0f;
    float m0b = sinf(lfo_end) * 12.0f, m1b = cosf(lfo_end) * 12.0f;
    r->lfo = lfo_end > 6.2831853f ? lfo_end - 6.2831853f : lfo_end;
    float dm0 = (m0b - m0a) / frames, dm1 = (m1b - m1a) / frames;
    for (int f = 0; f < frames; f++) {
        float in = (L[f] + R[f]) * 0.5f;
        r->pre[r->prew] = in;
        int pr = r->prew - pre; if (pr < 0) pr += PRE_MAX;
        float x = r->pre[pr];
        if (++r->prew == PRE_MAX) r->prew = 0;
        for (int a = 0; a < AP; a++) {             /* diffusion */
            int len = (int)(AP_MS[a] * 44.1f), rp = r->apw[a] - len; if (rp < 0) rp += 1024;
            float d = r->ap[a][rp], y = -0.6f * x + d;
            r->ap[a][r->apw[a]] = x + 0.6f * y;
            r->apw[a] = (r->apw[a] + 1) & 1023;
            x = y;
        }
        float o[FDN], sum = 0;
        for (int k = 0; k < FDN; k++) {
            float mod = k == 0 ? m0a + dm0 * f : k == 1 ? m1a + dm1 * f : 0.0f;   /* slow chorus on two lines */
            o[k] = rd_frac(r->line[k], FDN_MAX, r->wp[k], dl[k] + mod + 14.0f);
            r->lp[k] += damp * (o[k] - r->lp[k]);
            o[k] = r->lp[k] * g[k];
            sum += o[k];
        }
        sum *= 2.0f / FDN;                         /* Householder feedback */
        for (int k = 0; k < FDN; k++) {
            r->line[k][r->wp[k]] = o[k] - sum + ((k & 1) ? -x : x);
            if (++r->wp[k] == FDN_MAX) r->wp[k] = 0;
        }
        float wl = (o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] + o[5])) * 0.5f;
        float wr = (o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] + o[6])) * 0.5f;
        L[f] = L[f] * (1.0f - 0.5f * mix) + wl * mix;
        R[f] = R[f] * (1.0f - 0.5f * mix) + wr * mix;
    }
}


/* ---------- effects ---------- */
/* Lo-Fi: worn tape and an old sampler in one knob. Wow and flutter (a wobbling short delay), a gentle low-pass that
   closes as it goes up, sample-rate and bit reduction past the middle, and a little hiss. 0 = off, untouched. */
static void lofi_block(oxz_t *s, float *L, float *R, int frames) {
    float amt = P(lofi);
    if (amt < 0.005f) return;
    float wow = (0.6f + 5.0f * amt) * 44.1f * 0.5f;                    /* wobble depth in samples */
    float cut = 16000.0f * powf(0.22f, amt);                            /* 16 kHz .. 3.5 kHz */
    float la = 1.0f - expf(-2.0f * (float)M_PI * cut / SR);
    float crush = amt > 0.45f ? (amt - 0.45f) / 0.55f : 0.0f;          /* second half: the sampler */
    float hold = 1.0f + crush * 3.0f;                                   /* 44.1 kHz down to ~11 kHz */
    float steps = crush > 0.0f ? powf(2.0f, 12.0f - 5.0f * crush) : 0.0f;   /* 12 bits down to 7 */
    float hiss = amt * amt * 0.004f;
    for (int f = 0; f < frames; f++) {
        s->lf_ph += 0.55f / SR * 6.2831853f; if (s->lf_ph > 6.2831853f) s->lf_ph -= 6.2831853f;
        s->lf_ph2 += 6.3f / SR * 6.2831853f; if (s->lf_ph2 > 6.2831853f) s->lf_ph2 -= 6.2831853f;
        s->lf_buf[0][s->lf_w] = L[f]; s->lf_buf[1][s->lf_w] = R[f];
        float d = wow * (1.6f + sinf(s->lf_ph) + 0.25f * sinf(s->lf_ph2));
        float rp = (float)s->lf_w - d; if (rp < 0) rp += LF_MAX;
        if (rp >= LF_MAX) rp = 0;                                  /* a hair below 0 rounds up to LF_MAX itself */
        int i = (int)rp, j = i + 1 < LF_MAX ? i + 1 : 0; float fr = rp - i;
        float l = s->lf_buf[0][i] + (s->lf_buf[0][j] - s->lf_buf[0][i]) * fr;
        float r = s->lf_buf[1][i] + (s->lf_buf[1][j] - s->lf_buf[1][i]) * fr;
        if (++s->lf_w == LF_MAX) s->lf_w = 0;
        if (crush > 0.0f) {
            s->lf_cnt += 1.0f;
            if (s->lf_cnt >= hold) { s->lf_cnt -= hold; s->lf_hold_l = roundf(l * steps) / steps; s->lf_hold_r = roundf(r * steps) / steps; }
            l += (s->lf_hold_l - l) * crush; r += (s->lf_hold_r - r) * crush;
        }
        float n = nrand(&s->noise) * hiss;
        s->lf_lp_l += la * (l + n - s->lf_lp_l); s->lf_lp2_l += la * (s->lf_lp_l - s->lf_lp2_l);
        s->lf_lp_r += la * (r + n - s->lf_lp_r); s->lf_lp2_r += la * (s->lf_lp_r - s->lf_lp2_r);
        float wet = fminf(1.0f, amt * 30.0f);                           /* in fully by 3%: a dry/wobble mix would comb-filter */
        L[f] += (softclip(s->lf_lp2_l * 1.15f) - L[f]) * wet;
        R[f] += (softclip(s->lf_lp2_r * 1.15f) - R[f]) * wet;
    }
}

static void drive_block(oxz_t *s, float *L, float *R, int frames) {
    float mix = P(dr_mix);
    if (mix < 0.001f) return;
    float amt = P(dr_amount), pre = 1.0f + 9.0f * amt * amt, make = 1.0f / (1.0f + 1.8f * amt);
    float ta = 1.0f - expf(-2.0f * (float)M_PI * (1200.0f + 14000.0f * P(dr_tone) * P(dr_tone)) / SR);
    for (int f = 0; f < frames; f++) {
        float l = softclip(L[f] * pre) * make, r = softclip(R[f] * pre) * make;
        s->drv_lp_l += ta * (l - s->drv_lp_l); s->drv_lp_r += ta * (r - s->drv_lp_r);
        L[f] += (s->drv_lp_l - L[f]) * mix;
        R[f] += (s->drv_lp_r - R[f]) * mix;
    }
}

static void delay_block(oxz_t *s, float *L, float *R, int frames) {
    float mix = P(dl_mix);
    if (mix < 0.001f && s->dly_time == 0) return;
    float target = (0.06f * powf(25.0f, P(dl_time))) * SR;          /* 60 ms .. 1.5 s */
    int ds = sync_ix(s->val[I_dl_sync], NDSYNC);
    if (ds) target = fminf((float)(DSYNC_BEATS[ds] * 60.0 / tempo(s) * SR), (float)(DLY_MAX - 4));   /* a note value */
    if (s->dly_time == 0) s->dly_time = target;
    float fb = 0.92f * P(dl_feedback);
    float la = 1.0f - expf(-2.0f * (float)M_PI * (2500.0f + 5000.0f * (1.0f - P(dark))) / SR);
    for (int f = 0; f < frames; f++) {
        s->dly_time += (target - s->dly_time) * 0.0004f;           /* glide, no zipper on time changes */
        float rp = (float)s->dly_w - s->dly_time;
        if (rp < 0) rp += DLY_MAX;
        if (rp >= DLY_MAX) rp = 0;                                 /* a hair below 0 rounds up to DLY_MAX itself */
        int i = (int)rp, j = i + 1 < DLY_MAX ? i + 1 : 0;
        float fr = rp - i;
        float dl = s->dly_l[i] + (s->dly_l[j] - s->dly_l[i]) * fr;
        float dr = s->dly_r[i] + (s->dly_r[j] - s->dly_r[i]) * fr;
        s->dly_lp_l += la * (dl - s->dly_lp_l); s->dly_lp_r += la * (dr - s->dly_lp_r);
        /* ping-pong: the input enters on the left, each repeat crosses sides */
        s->dly_l[s->dly_w] = (L[f] + R[f]) * 0.5f + s->dly_lp_r * fb;
        s->dly_r[s->dly_w] = s->dly_lp_l * fb;
        if (++s->dly_w == DLY_MAX) s->dly_w = 0;
        L[f] += dl * mix; R[f] += dr * mix;
    }
}

static void sub_block(oxz_t *s, float *L, float *R, int frames) {
    float lvl = P(sb_level);
    int held = s->sub_target >= 0 && lowest_key(s) >= 0;
    if (lvl < 0.001f && s->sub_env < 0.0001f) return;
    float target = s->sub_target >= 0 ? s->sub_target + (-24.0f + roundf(P(sb_tune) * 24.0f)) : 0;
    float glide = expf(-1.0f / (SR * (0.03f + 0.35f * P(sb_drop))));    /* Drop: how slowly it falls into pitch */
    float glide_target = s->sub_target >= 0 ? (float)s->sub_target : 0;
    float att = 1.0f / (0.006f * SR), rel = expf(-1.0f / (0.12f * SR));
    for (int f = 0; f < frames; f++) {
        s->sub_glide = glide_target + (s->sub_glide - glide_target) * glide;
        float n = s->sub_glide + (target - glide_target);
        float hz = note_hz(n);
        s->sub_ph += hz / SR;
        if (s->sub_ph >= 1.0f) s->sub_ph -= 1.0f;
        if (held) { s->sub_env += att; if (s->sub_env > 1.0f) s->sub_env = 1.0f; }
        else s->sub_env *= rel;
        float x = softclip(sinf(s->sub_ph * 6.2831853f) * 1.25f) * s->sub_env * lvl * 0.3f;
        L[f] += x; R[f] += x;
    }
    s->sub_note = s->sub_glide;
}

/* The sequencer, once per block: the held keys (lowest first, spread over Octaves) play the pattern, one step per Rate,
 * locked to the song position while the host plays and free at its tempo when stopped. Gate is how much of a step a
 * note lasts. A key going down starts the pattern at once; letting every key go stops it. */
static void seq_release(oxz_t *s) {   /* the step's notes let go (directly: the mono lead must not glide to a held key) */
    for (int k = 0; k < s->seq_n; k++)
        for (int j = 0; j < MAXV; j++)
            if (s->v[j].active && s->v[j].held && s->v[j].key == s->seq_notes[k]) { s->v[j].held = 0; s->v[j].pedal = 0; }
    s->seq_n = 0;
}
static void seq_play(oxz_t *s, int note, float vel) {
    if (note < 0 || note > 127 || s->seq_n >= 64) return;
    note_on(s, note, vel);
    s->seq_notes[s->seq_n++] = note;
}
static void sequencer(oxz_t *s, int frames) {
    int mode = sync_ix(s->val[I_seq], NSEQ);
    if (!mode) {
        if (s->seq_mode_was) seq_release(s);
        s->seq_mode_was = 0;
        return;
    }
    s->seq_mode_was = mode;
    int held[128], nh = 0, down = 0;
    float vsum = 0;
    for (int k = 0; k < 128; k++) down += s->keys[k] != 0;
    if (s->val[I_seq_hold] > 0.5f) {         /* Hold: the chord keeps playing after the keys go up; a new chord replaces it */
        if (down) {
            if (s->latch_fresh) { memset(s->latch, 0, sizeof s->latch); s->latch_fresh = 0; }
            for (int k = 0; k < 128; k++) if (s->keys[k]) s->latch[k] = 1;
        } else s->latch_fresh = 1;
        s->latch_n = 0;
        for (int k = 0; k < 128; k++) if (s->latch[k]) { held[nh++] = k; vsum += s->kvel[k]; s->latch_n++; }
    } else {
        if (s->latch_n) { memset(s->latch, 0, sizeof s->latch); s->latch_n = 0; }
        s->latch_fresh = 1;
        for (int k = 0; k < 128; k++) if (s->keys[k]) { held[nh++] = k; vsum += s->kvel[k]; }
    }
    if (!nh) { seq_release(s); s->seq_free = 0; s->seq_last = -1; s->seq_count = 0; return; }
    double beats = SRATE_BEATS[sync_ix(s->val[I_seq_rate], NSRATE)];
    double pos;
    if (s->playing && s->ppq >= 0) pos = s->ppq / beats;
    else { pos = s->seq_free; s->seq_free += frames / SR * tempo(s) / 60.0 / beats; }
    long step = (long)floor(pos);
    double frac = pos - step;
    float gate = s->val[I_seq_gate] * 0.01f, vel = vsum / nh;
    /* Swing: every second step comes late, by up to 40% of a step (the first of each pair grows to match) */
    double sw = 0.4 * s->val[I_seq_swing] * 0.01;
    int odd = (int)(step & 1);
    if (step != s->seq_last && (!odd || frac >= sw || s->seq_last < 0)) {
        seq_release(s);
        s->seq_last = step;
        s->seq_gated = 0;
        s->seq_tstart = pos;
        s->seq_len = (odd ? (double)step + 1.0 : (double)step + 1.0 + sw) - pos;   /* up to the next step's start */
        if (s->seq_len < 0.05) s->seq_len = 0.05;
        int oct = (int)(s->val[I_seq_oct] + 0.5f), list[64], nl = 0;
        if (oct < 1) oct = 1;
        if (oct > 3) oct = 3;
        for (int o = 0; o < oct; o++) for (int k = 0; k < nh && nl < 64; k++) list[nl++] = held[k] + 12 * o;
        long c = s->seq_count++;
        float accent = (step % 4) == 0 ? 1.0f : 1.0f - s->val[I_seq_accent] * 0.01f;   /* Accent: the beat stronger (18: as before) */
        switch (mode) {
        case 1: seq_play(s, list[c % nl], vel * accent); break;
        case 2: seq_play(s, list[nl - 1 - c % nl], vel * accent); break;
        case 3: { int per = nl > 1 ? 2 * nl - 2 : 1; int i = (int)(c % per); seq_play(s, list[i < nl ? i : per - i], vel * accent); } break;
        case 4: { s->seq_rnd = s->seq_rnd * 1664525u + 1013904223u; seq_play(s, list[(s->seq_rnd >> 8) % (unsigned)nl], vel * accent); } break;
        case 5: for (int k = 0; k < nl; k++) seq_play(s, list[k], vel * accent); break;
        case 6: { static const unsigned char PULSE[16] = {1,0,0,1, 0,0,1,0, 1,0,0,1, 0,0,1,0};   /* a 3-3-2 pulse */
                  if (PULSE[((step % 16) + 16) % 16]) for (int k = 0; k < nl; k++) seq_play(s, list[k], vel * accent); } break;
        case 7: if (c % 2 == 0) seq_play(s, list[0], vel * accent);   /* the bass, then the rest of the chord */
                else for (int k = 1; k < nl; k++) seq_play(s, list[k], vel * 0.85f);
                if (nl == 1 && c % 2) seq_play(s, list[0] + 12, vel * 0.85f);
                break;
        }
    }
    if (!s->seq_gated && s->seq_last >= 0 && pos - s->seq_tstart >= gate * s->seq_len) { seq_release(s); s->seq_gated = 1; }
}

static void render(void *inst, int16_t *out, int frames) {
    oxz_t *s = inst;
    set_tune(s->val[I_a4]);
    const bank_t *b = __atomic_load_n(&g_bank, __ATOMIC_ACQUIRE);
    float L[128], R[128];
    memset(L, 0, sizeof L); memset(R, 0, sizeof R);
    memset(s->bus_l, 0, sizeof s->bus_l); memset(s->bus_r, 0, sizeof s->bus_r);
    if (frames > 128) frames = 128;
    float dt = frames / SR, motion = P(motion);
    double mph = motion_phase(s, frames);   /* >= 0: Motion synced to the tempo */
    /* nothing may ring on with no key down: the host's Stop lets go of everything, and a voice still marked held when
     * no key is (a note-off that never came) is let go too. Tails (release, reverb, echoes) still ring out. */
    {
        int any = s->pedal_down || (s->latch_n && sync_ix(s->val[I_seq], NSEQ) && !s->stop_req);   /* Hold plays on */
        for (int n = 0; n < 128 && !any; n++) any = s->keys[n];
        if (s->stop_req || !any) {
            s->chan_press = 0.0f;
            if (s->stop_req) { memset(s->keys, 0, sizeof s->keys); s->pedal_down = 0; memset(s->latch, 0, sizeof s->latch); s->latch_n = 0; s->latch_fresh = 1; }
            for (int k = 0; k < MAXV; k++) if (s->v[k].active && (s->v[k].held || s->v[k].pedal)) { s->v[k].held = 0; s->v[k].pedal = 0; }
            s->stop_req = 0;
        }
    }
    if (s->fav_gen != g_fav_gen) { fav_mirror(s); sync_browse(s); s->rev++; }   /* another OxZygen changed the stars */
    read_slots(s);
    sequencer(s, frames);
    float rel_secs = 0.12f + 5.5f * powf(P(release), 1.6f);  /* Release: 0.12 s .. 5.6 s */
    float at_amt = I_at_depth >= 0 ? P(at_depth) : 0.0f, at_k = 1.0f - expf(-dt / 0.03f), press_max = 0.0f;   /* Pressure */
    float sus = P(env_sustain), ds_k = expf(-dt / (0.05f * powf(200.0f, P(env_decay))));   /* FX 2: Decay 0.05 .. 10 s */
    float rel_mul = expf(-1.0f / (SR * rel_secs / 4.6f));     /* -40 dB over rel_secs */
    int held_any = 0;

    for (int k = 0; k < MAXV; k++) {
        voice_t *v = &s->v[k];
        if (!v->active) continue;
        int L_ = v->layer;
        const slot_t *sl = &s->slot[v->slot];
        if (L_ != L_BELLS && L_ != L_VOWELS && L_ != L_SYNTH && (!b || !b->ok)) { v->active = 0; continue; }
        held_any |= v->held || v->pedal;
        if (sl->layer != L_ || sl->inst != v->inst) { v->held = 0; v->pedal = 0; }   /* the slot changed sound: let it go */
        float lgain = sl->layer == L_ ? sl->gain : 0.0f;
        if (at_amt > 0.0f) {   /* Pressure: pressing harder swells the note (up to +3.5 dB) */
            float tgt = (v->held || v->pedal) ? fmaxf(v->press, s->chan_press) : v->prs;
            v->prs += (tgt - v->prs) * at_k;
            lgain *= 1.0f + 0.5f * at_amt * v->prs;
            if (v->prs > press_max) press_max = v->prs;
        }
        if (sus < 0.999f || v->ds < 0.999f) {   /* FX 2 Sustain below 100: the held note falls to it over Decay */
            if (v->held || v->pedal) v->ds = sus + (v->ds - sus) * ds_k;
            lgain *= v->ds;
        }
        v->t += dt;
        float pm = s->bend;
        if (L_ == L_CHOIR || L_ == L_TEXTURE || L_ == L_STRINGS) {
            if (mph >= 0 && s->modwheel < 0.01f) v->drift = 6.2831853f * (float)mph;   /* synced: every voice sways together */
            else v->drift += dt * (0.3f + 0.4f * motion + 3.0f * s->modwheel);
            pm += sinf(v->drift) * (0.06f * (0.3f + motion) + 0.22f * s->modwheel);   /* slow ensemble drift; wheel: wider and faster */
        } else if (L_ == L_WINDS || L_ == L_VOWELS || (L_ == L_SYNTH && v->inst == 1)) {
            v->lfo += dt * 6.2831853f * (4.6f + 1.2f * motion) * powf(4.0f, 2.0f * P(vib_rate) - 1.0f);   /* FX 2 Rate: x0.25 .. x4 */
            float onset = fminf(1.0f, fmaxf(0.0f, (v->t - 0.25f) / 0.6f));   /* vibrato grows after the attack */
            float depth = (L_ == L_WINDS ? sl->k1 * 0.35f + motion * 0.25f : 0.12f + 0.3f * motion) * 0.6f
                          ;   /* semitones peak (x0.25 below) */
            depth = knob3(P(vib_depth), depth, fmaxf(depth, 1.2f));   /* FX 2 Depth: none .. as designed (50) .. deep */
            pm += sinf(v->lfo) * (depth * onset * 0.25f + s->modwheel * 0.5f + at_amt * v->prs * 0.45f);   /* wheel / pressure: deeper */
        }
        float pmul = exp2f(pm / 12.0f);
        switch (L_) {
        case L_CHOIR: case L_WINDS: case L_STRINGS: case L_SAMPLED:
                        render_samples(s, v, L, R, frames, lgain, pmul, rel_mul); break;
        case L_SYNTH:   render_synth(s, v, s->bus_l[v->slot], s->bus_r[v->slot], frames, lgain, pmul, rel_mul); break;
        case L_VOWELS:  render_vowels(s, v, L, R, frames, lgain, pmul, rel_mul); break;
        case L_BELLS:   render_bells(s, v, L, R, frames, lgain, pmul, rel_mul); break;
        case L_SCAPE:   render_scape(s, v, L, R, frames, lgain, pmul, rel_mul, b); break;
        default:        render_texture(s, v, L, R, frames, lgain, pmul, rel_mul, b); break;
        }
        if (L_ == L_BELLS) { if (v->env < 0.0005f) v->active = 0; }
        else if (L_ == L_SAMPLED && STRUCK(v->inst)) {   /* struck: done once every source has rung out, or damped away */
            int live = 0;
            for (int q = 0; q < v->nsrc; q++) live |= !v->s[q].done;
            if (!live || v->env < 0.0005f) v->active = 0;
        }
        else if (!v->held && !v->pedal && v->env < 0.001f) v->active = 0;     /* -60 dB: the reverb carries the rest */
    }

    for (int i = 0; i < 2; i++)                 /* each slot's synth voices through its own chorus */
        if (s->slot[i].layer == L_SYNTH) chorus_block(s->ch[i], s->slot[i].k3, s->bus_l[i], s->bus_r[i], L, R, frames);
    drive_block(s, L, R, frames);
    lofi_block(s, L, R, frames);
    /* Filter (the "dark" key): a resonant 12 dB low-pass over the whole sound. Open at 0; sweeping down, the
       resonance rises so it sings like a synth filter; Motion makes the cutoff breathe slowly. Air (a lift above
       ~5 kHz) comes after it, so it brightens what the filter lets through instead of fighting it. */
    float dark = P(dark), air = P(air);
    float fc = 20000.0f * powf(0.045f, powf(dark, 1.5f)) * (0.64f + 0.36f * (1.0f - dark));   /* 20 kHz .. ~580 Hz */
    if (mph >= 0) s->flt_ph = 6.2831853f * (float)mph;
    else s->flt_ph += frames / SR * 6.2831853f * (0.07f + 0.25f * motion) * powf(4.0f, 2.0f * P(flt_rate) - 1.0f);
    if (s->flt_ph > 6.2831853f) s->flt_ph -= 6.2831853f;
    float fdep = 0.35f * motion * fminf(1.0f, dark * 4.0f);
    fdep = knob3(P(flt_lfo), fdep, fmaxf(fdep, 1.5f * fminf(1.0f, dark * 4.0f)));             /* FX 2: up to +-1.5 octaves */
    fc *= exp2f(sinf(s->flt_ph) * fdep);                                                    /* drift: +-1/3 octave as designed */
    fc *= exp2f(1.5f * at_amt * press_max);                                                 /* Pressure opens the Filter (1.5 oct) */
    if (s->flt_fc <= 0.0f) s->flt_fc = fc;
    s->flt_fc += (fc - s->flt_fc) * 0.35f;                                                   /* glide, no zipper */
    svfc_t fcf = svf_coef(fminf(s->flt_fc, 0.45f * SR), fminf(8.0f, (0.707f + 2.0f * dark * dark) * powf(3.0f, 2.0f * P(flt_res) - 1.0f)));   /* Q 0.7 .. 2.7; FX 2 Resonance x0.33 .. x3 */
    float comp = 1.0f / (1.0f + 0.35f * dark * dark);                                        /* the peak adds level: trim */
    float aa = 1.0f - expf(-2.0f * (float)M_PI * 5000.0f / SR);
    for (int f = 0; f < frames; f++) {
        float l = dark > 0.002f ? svf_lp(&s->flt[0], &fcf, L[f]) * comp : L[f];
        float r = dark > 0.002f ? svf_lp(&s->flt[1], &fcf, R[f]) * comp : R[f];
        s->air_l += aa * (l - s->air_l); s->air_r += aa * (r - s->air_r);
        L[f] = l + (l - s->air_l) * air * 0.9f;
        R[f] = r + (r - s->air_r) * air * 0.9f;
    }
    delay_block(s, L, R, frames);
    reverb_block(s, L, R, frames);
    sub_block(s, L, R, frames);          /* after the reverb: the sub stays dry and centred */

    float lvl = P(master) * 1.25f;
    lvl *= lvl;
    for (int f = 0; f < frames; f++) {
        float l = softclip(L[f] * lvl), r = softclip(R[f] * lvl);
        out[2 * f] = (int16_t)(l * 32000.0f);
        out[2 * f + 1] = (int16_t)(r * 32000.0f);
    }

    /* the vents: glow follows the output level (fast up, ~0.5 s down), report frame changes */
    float pk = 0.0f;
    for (int f = 0; f < 2 * frames; f++) { float a = fabsf((float)out[f]) * (1.0f / 32000.0f); if (a > pk) pk = a; }
    float tgt = fminf(1.0f, sqrtf(pk) * 1.8f);         /* sqrt: quiet notes still light the vents */
    if (held_any) tgt = fmaxf(tgt, 0.25f);
    s->energy = tgt > s->energy ? tgt : s->energy * expf(-dt / 0.5f);
    (void)motion;
    int frame = (int)(fminf(1.0f, s->energy) * (VENT_LEVELS - 1) + 0.5f);
    if (frame != s->orb_frame) { s->orb_frame = frame; s->val[I_orb] = (float)frame; s->rev++; }
}

static const mpc_engine_t ENGINE = { create, destroy, midi, set_param, get_param, render, NULL, song_pos };
const mpc_engine_t *mpc_engine(void) { return &ENGINE; }
