// Game's HDR (strong): the parts of hdr_grade.c that only read and write the structures they are given, for the host and t_hdr_grade.c
#pragma once
#include <stdint.h>

int dm_hdr_grade_available(void);                                   // the running build has a grade (the profile's hdr_grade)
void dm_hdr_grade_frame(int strong, uint8_t *on, uint16_t *peak);   // vi::QueryDisplayHdrStatus's output pointers, once a frame

#define HDR_GRADE_MAX 32       // tone map objects followed at once
#define HDR_GRADE_CAP 10000    // nits: PQ's limit, so the peak vi reports is what bounds the extended maximum
typedef struct { float t, p; } hdr_grade_curve;   // the tone map's threshold and exponent (hdr_grade.c)
typedef struct { uint8_t *obj; hdr_grade_curve own; } hdr_grade_kept;
typedef struct { hdr_grade_kept kept[HDR_GRADE_MAX]; int n; hdr_grade_curve set; } hdr_grade_state;   // the game's own curve of each object changed, and the one written there

static inline int hdr_grade_curve_ok(hdr_grade_curve c) { return c.t >= 0 && c.t < 1 && c.p >= 0.25f && c.p <= 8; }   // false for a NaN too

// The preset's extended maximum beside the peak (framework +0x238), when the query's pointers are the framework's fields (+0x233 and +0x236)
static inline void hdr_grade_lift_cap(uint8_t *on, uint16_t *peak) {
    if (on && peak && (uint8_t *)peak - on == 3) peak[1] = HDR_GRADE_CAP;
}

static inline int hdr_grade_ptr(const void *p) { return p && !((uintptr_t)p & 7); }

// Set t and p in the tone map object of every view (c NULL: put the game's own values back). table: +0x50 the view count, +0x58 the views, 0x60 bytes each, the scene first; the
// scene's +0x1a70 is the tone map object; its t is the float at +0x230, its p at +0x250. Returns the number of objects holding c.
// Values that are not the ones written are the game's (a new object, or parameters it loaded again): they are kept and replaced. Objects no longer in the table are forgotten.
static inline int hdr_grade_views(hdr_grade_state *s, void *table, const hdr_grade_curve *c) {
    hdr_grade_state next = {.n = 0}; if (c) next.set = *c;
    uint8_t *t = table, *views = hdr_grade_ptr(t) ? *(uint8_t **)(t + 0x58) : NULL;
    uint32_t count = hdr_grade_ptr(views) ? *(uint32_t *)(t + 0x50) : 0;
    for (uint32_t i = 0; i < count && i < HDR_GRADE_MAX; i++) {
        uint8_t *scene = *(uint8_t **)(views + i * 0x60), *obj = hdr_grade_ptr(scene) ? *(uint8_t **)(scene + 0x1a70) : NULL;
        if (!hdr_grade_ptr(obj)) continue;
        int seen = 0; for (int k = 0; k < next.n; k++) seen |= next.kept[k].obj == obj;
        if (seen) continue;
        float *t_at = (float *)(obj + 0x230), *p_at = (float *)(obj + 0x250); hdr_grade_curve own = {*t_at, *p_at};
        for (int k = 0; k < s->n; k++) if (s->kept[k].obj == obj) {
            if (own.t == s->set.t) own.t = s->kept[k].own.t;
            if (own.p == s->set.p) own.p = s->kept[k].own.p;
        }
        if (!hdr_grade_curve_ok(own)) continue;   // not a tone map's values: the object is not set up yet
        hdr_grade_curve want = c ? *c : own;
        if (*t_at != want.t) *t_at = want.t;
        if (*p_at != want.p) *p_at = want.p;
        if (c) next.kept[next.n++] = (hdr_grade_kept){obj, own};
    }
    *s = next;
    return s->n;
}
