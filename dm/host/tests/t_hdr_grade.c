// Game's HDR (strong), dm/gfx/hdr_grade.h: the game's own tone map object of every view takes the profile's t and p while the mode is on and has the game's values back after it, and
// the preset's extended maximum is lifted beside the peak vi writes. The structures are laid out as Ocarina of Time v131072 has them. Also the curve itself with the profile's values
// make -C dm/host/tests GAME=<id> build/t_hdr_grade && dm/host/tests/build/t_hdr_grade
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../gfx/hdr_grade.h"
#include "game_profile.h"

static int cases, failed;
#define EXPECT(n, want, got) do { double w_ = (want), g_ = (got); int ok_ = fabs(w_ - g_) < 1e-4; cases++; failed += !ok_; printf("%s expected %g → got %g %s\n", n, w_, g_, ok_ ? "✓" : "✗"); } while (0)

typedef struct { uint8_t *table, *views, *scene[4], *obj[4]; } world;
static float *fld(uint8_t *obj, int off) { return (float *)(obj + off); }
static uint8_t *obj_new(void) { uint8_t *o = calloc(1, 0x300); *fld(o, 0x230) = 0.65f; *fld(o, 0x250) = 0.75f; *fld(o, 0x270) = 0.1f; return o; }
static world world_new(void) {
    world w; w.table = calloc(1, 0x100); w.views = calloc(4, 0x60);
    *(uint32_t *)(w.table + 0x50) = 4; *(uint8_t **)(w.table + 0x58) = w.views;
    for (int i = 0; i < 4; i++) { w.scene[i] = calloc(1, 0x2000); w.obj[i] = obj_new(); *(uint8_t **)(w.views + i * 0x60) = w.scene[i]; *(uint8_t **)(w.scene[i] + 0x1a70) = w.obj[i]; }
    return w;
}
// the fragment shader's stretch of the ACES-fitted luminance l (774f2663242dbfcf)
static double curve(double l, double t, double p, double m) {
    if (l <= t) return l;
    double k = 1 - t, x = (l - t) / k, a = (m - t) / k;
    return t + k * a * x / (1 + (a - 1) * pow(1 - x, p));
}

int main(void) {
    hdr_grade_state s = {0}; hdr_grade_curve c = {0.3f, 2};
    world w = world_new();
    *(uint8_t **)(w.views + 3 * 0x60) = w.scene[0];   // the fourth view shares the first one's scene
    *(uint8_t **)(w.scene[2] + 0x1a70) = NULL;        // the third view has no tone map
    EXPECT("two tone maps set (one shared by two views, one view without)", 2, hdr_grade_views(&s, w.table, &c));
    EXPECT("  t", 0.3, *fld(w.obj[0], 0x230)); EXPECT("  p", 2, *fld(w.obj[1], 0x250)); EXPECT("  s untouched", 0.1, *fld(w.obj[0], 0x270));
    EXPECT("  a second frame keeps them", 2, hdr_grade_views(&s, w.table, &c)); EXPECT("  and the game's own p", 0.75, s.kept[0].own.p);
    *fld(w.obj[0], 0x250) = 0.9f;   // the game loads its parameters again
    hdr_grade_views(&s, w.table, &c); EXPECT("new parameters of the game: replaced again", 2, *fld(w.obj[0], 0x250)); EXPECT("  and kept as its own", 0.9, s.kept[0].own.p); EXPECT("  its t as before", 0.65, s.kept[0].own.t);
    c.p = 3; hdr_grade_views(&s, w.table, &c); EXPECT("another strength while it runs", 3, *fld(w.obj[1], 0x250)); EXPECT("  the game's own stays known", 0.75, s.kept[1].own.p);
    uint8_t *late = obj_new(); *(uint8_t **)(w.scene[2] + 0x1a70) = late;
    EXPECT("a tone map made later", 3, hdr_grade_views(&s, w.table, &c)); EXPECT("  is set too", 3, *fld(late, 0x250));
    EXPECT("the mode left: nothing held", 0, hdr_grade_views(&s, w.table, NULL));
    EXPECT("  the game's t back", 0.65, *fld(w.obj[0], 0x230)); EXPECT("  its newest p back", 0.9, *fld(w.obj[0], 0x250)); EXPECT("  the others'", 0.75, *fld(w.obj[1], 0x250)); EXPECT("  the late one's", 0.75, *fld(late, 0x250));
    *fld(w.obj[1], 0x250) = 0; *fld(w.obj[0], 0x230) = NAN;
    EXPECT("objects not set up yet are left alone", 1, hdr_grade_views(&s, w.table, &c)); EXPECT("  p 0 stays", 0, *fld(w.obj[1], 0x250));
    hdr_grade_state none = {0};
    EXPECT("no view table yet", 0, hdr_grade_views(&none, NULL, &c));
    *(uint8_t **)(w.table + 0x58) = NULL; EXPECT("a table without views", 0, hdr_grade_views(&none, w.table, &c));

    uint8_t fw[0x240]; memset(fw, 0, sizeof fw); uint16_t *f = (uint16_t *)(void *)fw; f[0x238 / 2] = 710;
    hdr_grade_lift_cap(fw + 0x230, f + 0x236 / 2); EXPECT("pointers that are not the framework's fields: the cap stays", 710, f[0x238 / 2]);
    hdr_grade_lift_cap(fw + 0x233, NULL); hdr_grade_lift_cap(fw + 0x233, f + 0x236 / 2); EXPECT("the framework's: the cap lifted to PQ's limit", 10000, f[0x238 / 2]);

    // The curve at the profile's t and p against the game's own, over the headrooms of an XDR screen: the game's picture up to t, never under the game's HDR above it, rising all the
    // way, continuous in value and slope at t, and at the extended maximum exactly where ACES is at 1.0 (no clip before it)
    static const struct { const char *build; uint64_t views; hdr_grade_curve c; } rows[] = { {NULL, 0, {0.2f, 2.5f}} };   // Ocarina of Time's row (game.tsv; t_game_profile reads the runtime rows)
    hdr_grade_curve g = rows[0].c; EXPECT("the profile's curve is a valid one", 1, hdr_grade_curve_ok(g));
    static const double ms[] = {1.05, 1.6, 3.5, 5.25, 16};
    for (unsigned i = 0; i < sizeof ms / sizeof *ms; i++) {
        double m = ms[i], last = 0, worst = 0; int rises = 1, above = 1;
        for (int k = 0; k <= 4096; k++) {
            double l = k / 4096.0, o = curve(l, g.t, g.p, m), game = curve(l, 0.65, 0.75, fmin(m, 710 / 203.0));
            if (o <= last && k) rises = 0;
            if (o < game - 1e-9) above = 0;
            worst = fmax(worst, o - last); last = o;
        }
        char n[96]; snprintf(n, sizeof n, "M %.2f: rises with the scene", m); EXPECT(n, 1, rises);
        EXPECT("  never under the game's own HDR", 1, above); EXPECT("  ends at M", m, last);
        EXPECT("  slope 1 leaving t", 1, fabs((curve(g.t + 1e-6, g.t, g.p, m) - g.t) / 1e-6 - 1) < 1e-3);
        printf("  largest step of 1/4096: %.4f\n", worst);
    }
    printf("%d cases, %d failed\n", cases, failed);
    return failed != 0;
}
