// Game's HDR (strong), DM_HDR=3: the game's own HDR tone map with its highlights expanded further (docs/reference/rendering.md, Stronger highlights from the game's own tone map).
//
// agl's HDR tone map takes the ACES-fitted luminance l above a threshold t and stretches it toward the extended maximum M (1.0 = paper white). With k = 1 - t, x = (l - t) / k and
// a = (M - t) / k:   l' = t + k a x / (1 + (a - 1)(1 - x)^p)
// Its slope at t is 1 whatever M and p are, so everything up to t is the game's picture, and l' reaches M where ACES reaches 1.0. p says how soon the curve leaves the SDR one.
// The game's t is 0.65 and p 0.75, while its exposure keeps 99 % of a daylight frame under 0.51 and 99.9 % under 0.78 of paper white, so hardly a pixel is expanded and the picture
// looks like SDR. The mode lowers t and raises p, and lifts the preset's cap on M so that the brightest highlights reach what the screen shows now. The tone map runs before the UI
// is drawn, so menus and text keep paper white.
//
// The parameters are data the game reads every frame. vi::QueryDisplayHdrStatus, which it calls once at the start of each frame, is where the host sets them:
//   - the query's output pointers are fields of the framework object: on at +0x233, the peak at +0x236, and the preset's extended maximum at +0x238, which the game compares the peak
//     with right after the call and its renderer writes again later in the frame. Raising it there lifts the cap for that frame alone.
//   - t and p lie in each view's tone map object: view table -> scene -> object. The values the game had are kept and put back when the mode is left.
// The addresses are fixed ones, so a build takes part only when its profile names it (hdr_grade in game.tsv: main's build ID, the slot of the view table's pointer, t, p). Any other build
// runs the mode as Game's HDR.
#include "../host/hle.h"
#include "nvn/nvn_mtl.h"
#include "hdr_grade.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint64_t views; hdr_grade_curve c; } grade_row;

static const grade_row *grade_find(void) {   // the running build's row of the profile (game_profile.tsv); worked out once, the modules are loaded before the first call
    static grade_row found; static const grade_row *row; static _Atomic int done;
    if (!done) {
        const char *b = dm_main_build(); const dm_game_t *g = dm_game_cur();
        for (int i = 0; b && i < g->nhdr_grades; i++) {
            unsigned long long at; hdr_grade_curve c;
            if (strcmp(g->hdr_grades[i].key, b)) continue;
            if (sscanf(g->hdr_grades[i].val, "%llx %f %f", &at, &c.t, &c.p) == 3 && at && hdr_grade_curve_ok(c)) { found = (grade_row){at, c}; row = &found; }
            else LOG("[RED] HDR: the profile's hdr_grade row does not read: %s", g->hdr_grades[i].val);
        }
        done = 1;
    }
    return row;
}
int dm_hdr_grade_available(void) { return grade_find() != NULL; }

void dm_hdr_grade_frame(int strong, uint8_t *on, uint16_t *peak) {
    static hdr_grade_state st;
    const grade_row *r = grade_find();
    if (!r || (!strong && !st.n)) return;
    hdr_grade_curve c = r->c, other;   // DM_HDR_GRADE=<t>,<p>: another curve, for comparing strengths; read every frame, so DM_CTL's env changes it
    const char *e = strong ? getenv("DM_HDR_GRADE") : NULL;
    if (e && sscanf(e, "%f,%f", &other.t, &other.p) == 2 && hdr_grade_curve_ok(other)) c = other;
    if (strong) hdr_grade_lift_cap(on, peak);
    uint8_t *base = NULL;
    for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) base = g_mod[i].base;
    void **var = base ? *(void ***)(base + r->views) : NULL;
    int was = st.n, n = hdr_grade_views(&st, var ? *var : NULL, strong ? &c : NULL);
    if (n && !was) LOG("HDR: Game's HDR (strong): the game's tone map takes t %.2f and p %.2f instead of %.2f and %.2f, its extended maximum follows the screen (%d views)", (double)c.t, (double)c.p, (double)st.kept[0].own.t, (double)st.kept[0].own.p, n);
    if (was && !st.n) LOG("HDR: the game's tone map has its own t and p again");
}
