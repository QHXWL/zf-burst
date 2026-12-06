/* zf-burst v0.4: the shared state block in core.memory (one escaped FX_MEMORY_ALLOCATE buffer, identity-mapped DRAM).
 * The module (EL0) writes the configuration words with aligned 4-byte FX_MACHINE_WRITEs; the EL1 payload reads them and
 * owns everything from +0x40 on. The payload finds the block through the 8-byte pointer at cave A + 8 (ZFB_CAVE_STATE_OFF).
 * Layout is fixed: offsets are checked below and by the host tests. */
#ifndef ZFB_STATE_H
#define ZFB_STATE_H
#include <stdint.h>
#include <stddef.h>

#define ZFB_STATE_MAGIC     0x5346425Au   /* "ZBFS" */
#define ZFB_CAVE_MAGIC      0x4342465Au   /* "ZFBC", cave A + 0 */
#define ZFB_CAVE_STATE_OFF  8u            /* cave A + 8: u64 state block address */
#define ZFB_FRAMES          256u
#define ZFB_NEF_CAP         0x30000u      /* = NEF_OUT_CAP: NEF header (<= 0x2FE00) + 512 B zero pad at end */
#define ZFB_PNG_CAP         0x1800u
#define ZFB_JREQ_BYTES      0x290u        /* writer request in explicit-segment mode 3 */
#define ZFB_SEG_MAX         27u

/* config.flags */
#define ZFB_F_GRADE         1u            /* JPEG grade / star follow the camera (hook_hold before Y_ALLOC) */
#define ZFB_F_RAWMOD        2u            /* C15/C30 RAW + Image quality unlock active */

/* frame record states */
enum { ZFB_FR_FREE = 0u, ZFB_FR_CLAIM, ZFB_FR_TRACKED, ZFB_FR_HELD };

/* per-card Sink 0 dispatch actions (shared between hsfc.c and host tests) */
enum { ZFB_ACT_JPG_ONLY = 0u, ZFB_ACT_NEF_ONLY, ZFB_ACT_BOTH, ZFB_ACT_CANCEL_ONLY };

static inline int zfb_two_lists_vals(uint32_t role, uint32_t pri, uint32_t n_list,
                                     uint32_t c0, uint32_t c1, uint32_t sink1,
                                     uint32_t id0, uint32_t id1) {
    return role >= 1u && role <= 3u && pri <= 1u &&
           n_list == 2u && c0 == 1u && c1 == 1u && sink1 == 0u &&
           (id0 & 0xFu) == 0u && (id1 & 0xFu) == 0u &&
           ((id0 >> 29) & 3u) == pri && ((id1 >> 29) & 3u) == (pri ^ 1u);
}

static inline uint32_t zfb_card_action(uint32_t qual, uint32_t role, int is_dual, int is_sec) {
    if (qual == 1u) { /* RAW-only */
        if (!is_dual || role == 1u) return ZFB_ACT_NEF_ONLY;
        return is_sec ? ZFB_ACT_CANCEL_ONLY : ZFB_ACT_NEF_ONLY;
    }
    /* RAW + JPEG/HEIF */
    if (!is_dual || role == 1u) return ZFB_ACT_BOTH;
    if (role == 2u) return is_sec ? ZFB_ACT_JPG_ONLY : ZFB_ACT_NEF_ONLY;
    return is_sec ? ZFB_ACT_JPG_ONLY : ZFB_ACT_BOTH; /* role 3: JPEG+JPEG */
}

struct zfb_frame {                        /* 64 bytes */
    uint64_t r, m, e;                     /* request block, metadata, ring slot */
    uint32_t state;
    uint8_t qual, role, pri, grade;       /* snapshot at submit: 0 RAW+JPEG / 1 RAW; card role; pri slot; grade */
    uint8_t star, pad_b[3];               /* snapshot at submit: JPEG star (0/1) */
    uint32_t seq;
    int32_t result;                       /* last NEF write result */
    uint32_t pad[5];
};

struct zfb_icon {                         /* = stock 24-byte icon descriptor fields we serve */
    uint16_t flags, pad;
    uint32_t bytes;
    uint64_t va;
};

struct zfb_state {
    /* 0x000: written by the module */
    uint32_t magic;
    uint32_t armed;                       /* 0: every hook passes through to stock */
    uint32_t rate_mode;                   /* 0 follow camera, 1..6 = 2.0 .. 7.0 bpp */
    uint32_t c15_fps;                     /* 15 / 20 / 25 */
    uint32_t c30_fps;                     /* 30 / 25 / 20 */
    uint32_t pre_mode;                    /* 0 camera d3, 1 off, 2 on (tenths) */
    uint32_t tenths;                      /* 1..10 */
    uint32_t flags;
    uint32_t cfg_pad[8];
    /* 0x040: written by the payload */
    uint32_t kept;                        /* ring slots held for a NEF (busy guard) */
    uint32_t tracked;                     /* frame records in use */
    uint32_t n_submit, n_nef, n_jpeg_fallback, n_drop, n_fail;
    int32_t last_err;
    uint32_t applied_c15, applied_c30;    /* fps the sensor fraction hook last set (0 = stock) */
    uint32_t seq;
    uint32_t hdr_seq;                     /* frame whose NEF header is in nef_out (0 none) */
    uint32_t hdr_bytes, hdr_file, hdr_thumb;
    uint32_t n_hold;
    /* 0x080: text hook scratch (UTF-16LE), one buffer per string so both can be on screen */
    uint16_t buf_c15[8];
    uint16_t buf_c30[8];
    uint8_t pad0[0x10];
    /* 0x0B0: C20 / C25 icons: [0] 72x36 C20, [1] 72x36 C25, [2] 64x32 C20, [3] 64x32 C25, [4] 68x36 C20, [5] 68x36 C25 */
    struct zfb_icon icon[6];
    /* 0x110: TENC rate index + 1 of the slot that starts at each pool granule (0 unknown) */
    uint8_t gran_rate[456];
    uint8_t pad1[0x28];
    /* 0x300: writer request (mode 3), its attribute descriptors */
    uint8_t jreq[0x300];
    uint8_t attr[0x20];                   /* +0 -> dims, +0x18 -> thumb */
    uint8_t dims[0x20];
    uint8_t thumb[0x20];
    uint8_t pad2[0xA0];
    /* 0x700 */
    struct zfb_frame frames[ZFB_FRAMES];
    /* 0x4700 */
    uint8_t png[ZFB_PNG_CAP];
    uint8_t pad3[0x8000 - 0x4700 - ZFB_PNG_CAP];
    /* 0x8000 */
    uint8_t nef_out[ZFB_NEF_CAP];
};

#define ZFB_STATE_BYTES     ((uint32_t)sizeof(struct zfb_state))
#define ZFB_INIT_BYTES      ((uint32_t)offsetof(struct zfb_state, frames))   /* image copied in at install; the rest is zero */
#define ZFB_PNG_INIT_END    ((uint32_t)(offsetof(struct zfb_state, png) + ZFB_PNG_CAP))

_Static_assert(offsetof(struct zfb_state, armed) == 0x04u, "armed");
_Static_assert(offsetof(struct zfb_state, rate_mode) == 0x08u, "rate_mode");
_Static_assert(offsetof(struct zfb_state, c15_fps) == 0x0Cu, "c15_fps");
_Static_assert(offsetof(struct zfb_state, c30_fps) == 0x10u, "c30_fps");
_Static_assert(offsetof(struct zfb_state, pre_mode) == 0x14u, "pre_mode");
_Static_assert(offsetof(struct zfb_state, tenths) == 0x18u, "tenths");
_Static_assert(offsetof(struct zfb_state, flags) == 0x1Cu, "flags");
_Static_assert(offsetof(struct zfb_state, kept) == 0x40u, "kept");
_Static_assert(offsetof(struct zfb_state, n_nef) == 0x4Cu, "n_nef");
_Static_assert(offsetof(struct zfb_state, n_fail) == 0x58u, "n_fail");
_Static_assert(offsetof(struct zfb_state, last_err) == 0x5Cu, "last_err");
_Static_assert(offsetof(struct zfb_state, buf_c15) == 0x80u, "buf_c15 (text stub)");
_Static_assert(offsetof(struct zfb_state, buf_c30) == 0x90u, "buf_c30 (text stub)");
_Static_assert(offsetof(struct zfb_state, icon) == 0xB0u, "icons");
_Static_assert(offsetof(struct zfb_state, gran_rate) == 0x110u, "gran_rate");
_Static_assert(offsetof(struct zfb_state, jreq) == 0x300u, "jreq");
_Static_assert(offsetof(struct zfb_state, frames) == 0x700u, "frames");
_Static_assert(sizeof(struct zfb_frame) == 64u, "frame record");
_Static_assert(offsetof(struct zfb_state, png) == 0x4700u, "png");
_Static_assert(offsetof(struct zfb_state, nef_out) == 0x8000u, "nef_out");
_Static_assert(ZFB_STATE_BYTES == 0x38000u, "state size");

#endif
