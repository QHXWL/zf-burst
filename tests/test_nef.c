/* Host unit test of src/payload/nef.c (no camera, no sample files: the inputs are built here).
 *
 *   cc -std=c11 -Wall -Wextra -I src/payload -o test_nef tests/test_nef.c && ./test_nef
 *
 * Builds a synthetic frame JPEG header chunk (APP1 Exif with IFD0, IFD1 thumbnail, Exif IFD and a
 * Nikon MakerNote shaped like a Zf JPEG's) and a 640x424 preview in two pieces, runs nef_build for
 * every image area (FX, DX, 16:9, 1:1), every TicoRAW tier (1.0 .. 7.0 bpp) and MakerNote variants,
 * then parses the header as TIFF and checks every emitted field: IFD0 + SubIFD, BitsPerSample 14,
 * Compression 34713, strip offset / bytes, C7D5 f09 f0A f0B f0D f0F f10 (+ every field's CRC-16,
 * known f0F bytes for 3.0..7.0 bpp), MN 0x04 0x11 0x1B 0x3D 0x44 0x45 0x51 0x58 0x8C, PreviewIFD,
 * the copied preview and IFD1 thumbnail; plus error returns and truncated-input reads.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nef.c"

static int fails, checks;
static void ok(int c, const char *what, int k)
{
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s [case %d]\n", what, k);
    }
}

/* ---- little byte builder ------------------------------------------------- */

struct buf { uint8_t b[0x20000]; uint32_t n; };
static uint32_t add(struct buf *b, const void *p, uint32_t n)
{
    uint32_t at = b->n;
    if (p) memcpy(b->b + at, p, n); else memset(b->b + at, 0, n);
    b->n += n;
    return at;
}
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v); w16(p + 2, v >> 16); }
static uint32_t g16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t g32(const uint8_t *p) { return g16(p) | g16(p + 2) << 16; }
static void pad4(struct buf *b) { while (b->n & 3u) b->b[b->n++] = 0; }
static void padb(struct buf *b, uint32_t base) { while ((b->n - base) & 3u) b->b[b->n++] = 0; }

/* IFD writer: entries are added in order; values > 4 bytes go to a later area */
struct ifdw { struct buf *b; uint32_t base, at, n, i; };
static void ifd_begin(struct ifdw *w, struct buf *b, uint32_t base, uint32_t n)
{
    w->b = b; w->base = base; w->n = n; w->i = 0;
    padb(b, base);
    w->at = add(b, 0, 2 + 12 * n + 4);
    w16(b->b + w->at, n);
}
static const uint32_t TSZ[11] = { 0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8 };
/* returns position of the value (inline or in the value area) */
static uint32_t ifd_add(struct ifdw *w, uint32_t tag, uint32_t type, uint32_t count, const void *val)
{
    uint8_t *e = w->b->b + w->at + 2 + 12 * w->i++;
    uint32_t sz = TSZ[type] * count;
    w16(e, tag); w16(e + 2, type); w32(e + 4, count);
    if (sz <= 4) { if (val) memcpy(e + 8, val, sz); return (uint32_t)(e + 8 - w->b->b); }
    padb(w->b, w->base);
    uint32_t at = add(w->b, val, sz);
    w32(w->b->b + w->at + 2 + 12 * (w->i - 1) + 8, at - w->base);
    return at;
}
static uint32_t ifd_next_pos(const struct ifdw *w) { return w->at + 2 + 12 * w->n; }

/* ---- the synthetic camera data ------------------------------------------- */

static const uint8_t WB[32] = { 0x50, 3, 0, 0, 0, 2, 0, 0, 0xef, 2, 0, 0, 0, 2, 0, 0,
                                0, 2, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0 };
#define KELVIN 4700u
#define THUMB_BYTES 96u
#define MN8C_HEAD "I0\0\xff\x07\xfa"

struct src {
    struct buf chunk;          /* the JPEG header chunk */
    uint8_t thumb[THUMB_BYTES];
    uint8_t *pv; uint32_t pv_bytes;
};

/* has58: the MakerNote already carries a (wrong) 0x58; has8c: carries 0x8C (578 B) */
static void make_chunk(struct src *s, int has58, int has8c)
{
    struct buf *c = &s->chunk;
    c->n = 0;
    static const uint8_t soi_app1[] = { 0xff, 0xd8, 0xff, 0xe1, 0, 0, 'E', 'x', 'i', 'f', 0, 0 };
    add(c, soi_app1, sizeof soi_app1);
    uint32_t t = c->n;                                     /* TIFF base */
    static const uint8_t hdr[] = { 'I', 'I', 42, 0, 8, 0, 0, 0 };
    add(c, hdr, 8);

    struct ifdw i0, i1, ex, mn;
    uint8_t v[4];
    ifd_begin(&i0, c, t, 4);
    ifd_add(&i0, 0x010f, 2, 18, "NIKON CORPORATION");
    ifd_add(&i0, 0x0110, 2, 10, "NIKON Z f");
    w16(v, 1); ifd_add(&i0, 0x0112, 3, 1, v);
    uint32_t exif_ptr = ifd_add(&i0, 0x8769, 4, 1, 0);

    ifd_begin(&i1, c, t, 3);
    w32(c->b + ifd_next_pos(&i0), i1.at - t);
    w16(v, 6); ifd_add(&i1, 0x0103, 3, 1, v);
    uint32_t th_ptr = ifd_add(&i1, 0x0201, 4, 1, 0);
    w32(v, THUMB_BYTES); ifd_add(&i1, 0x0202, 4, 1, v);
    pad4(c);
    uint32_t th = add(c, s->thumb, THUMB_BYTES);
    w32(c->b + th_ptr, th - t);

    ifd_begin(&ex, c, t, 2);
    w32(c->b + exif_ptr, ex.at - t);
    static const uint8_t et[8] = { 1, 0, 0, 0, 250, 0, 0, 0 };
    ifd_add(&ex, 0x829a, 5, 1, et);
    uint32_t mn_ent = ex.at + 2 + 12;
    ifd_add(&ex, 0x927c, 7, 4, 0);                         /* count/offset patched below */
    pad4(c);
    uint32_t mo = c->n;
    static const uint8_t nik[] = { 'N', 'i', 'k', 'o', 'n', 0, 2, 0x11, 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0 };
    add(c, nik, sizeof nik);
    uint32_t mb = mo + 10;
    ifd_begin(&mn, c, mb, 7u + (uint32_t)has58 + (uint32_t)has8c);
    ifd_add(&mn, 0x0001, 7, 4, "0211");
    ifd_add(&mn, 0x0004, 2, 8, "FINE   ");
    ifd_add(&mn, 0x000c, 5, 4, WB);
    static const uint16_t hs[7] = { 11, 6064, 4040, 6064, 4040, 0, 0 };
    uint8_t hsb[14];
    for (int i = 0; i < 7; i++) w16(hsb + 2 * i, hs[i]);
    ifd_add(&mn, 0x001b, 3, 7, hsb);
    w16(v, 3); ifd_add(&mn, 0x0044, 3, 1, v);
    w16(v, KELVIN); ifd_add(&mn, 0x004f, 3, 1, v);
    if (has58) ifd_add(&mn, 0x0058, 7, 12, "0100\x11\x22\x33\x44\0\0\0");
    if (has8c) {
        uint8_t m8c[578] = { 0 };
        memcpy(m8c, MN8C_HEAD, 6);
        m8c[577] = 0x5a;
        ifd_add(&mn, 0x008c, 7, 578, m8c);
    }
    ifd_add(&mn, 0x00b6, 7, 8, "\xea\x07\x0c\x04\x14\x1a\x10\x00");
    uint8_t *me = c->b + mn_ent;
    w32(me + 4, c->n - mo);
    w32(me + 8, mo - t);
    w16(c->b + 4, 0);                                      /* APP1 length, big endian */
    uint32_t app1 = c->n - 4;
    c->b[4] = (uint8_t)(app1 >> 8); c->b[5] = (uint8_t)app1;
    static const uint8_t dqt[] = { 0xff, 0xdb, 0, 4, 0, 0 };
    add(c, dqt, sizeof dqt);
    while (c->n & 511u) c->b[c->n++] = 0;                  /* the chunk is 512-aligned */
}

static void make_preview(struct src *s)
{
    s->pv_bytes = 23456;
    s->pv = malloc(s->pv_bytes);
    static const uint8_t h[] = { 0xff, 0xd8, 0xff, 0xc0, 0, 17, 8, 0x01, 0xa8, 0x02, 0x80, 3 };
    for (uint32_t i = 0; i < s->pv_bytes; i++) s->pv[i] = (uint8_t)(i * 7u + 3u);
    memcpy(s->pv, h, sizeof h);
    s->pv[s->pv_bytes - 2] = 0xff; s->pv[s->pv_bytes - 1] = 0xd9;
    for (uint32_t i = 0; i < THUMB_BYTES; i++) s->thumb[i] = (uint8_t)(0xa0 + i);
    s->thumb[0] = 0xff; s->thumb[1] = 0xd8;
}

/* ---- TIFF reading of the output ------------------------------------------ */

struct ent { uint32_t type, count, val, pos; int found; };
static struct ent tag(const uint8_t *d, uint32_t lim, uint32_t base, uint32_t ifd, uint32_t t)
{
    struct ent e = { 0, 0, 0, 0, 0 };
    if (base + ifd + 2 > lim) return e;
    uint32_t n = g16(d + base + ifd);
    for (uint32_t i = 0; i < n && base + ifd + 2 + 12 * i + 12 <= lim; i++) {
        const uint8_t *p = d + base + ifd + 2 + 12 * i;
        if (g16(p) != t) continue;
        e.type = g16(p + 2); e.count = g32(p + 4); e.val = g32(p + 8); e.found = 1;
        uint32_t sz = TSZ[e.type < 11 ? e.type : 1] * e.count;
        e.pos = sz <= 4 ? (uint32_t)(p + 8 - d) : base + e.val;
    }
    return e;
}
/* tags strictly ascending, every out-of-line value inside [0, lim) */
static int ifd_sane(const uint8_t *d, uint32_t lim, uint32_t base, uint32_t ifd)
{
    if (base + ifd + 2 > lim) return 0;
    uint32_t n = g16(d + base + ifd), prev = 0;
    if (!n || base + ifd + 2 + 12 * n + 4 > lim) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *p = d + base + ifd + 2 + 12 * i;
        uint32_t t = g16(p), ty = g16(p + 2), sz = TSZ[ty < 11 ? ty : 1] * g32(p + 4);
        if (i && t <= prev) return 0;
        if (sz > 4 && base + g32(p + 8) + sz > lim) return 0;
        prev = t;
    }
    return 1;
}
static uint32_t crc_ref(const uint8_t *p, uint32_t n)
{
    uint32_t r = 0xffff;
    for (uint32_t i = 0; i < n; i++) {
        r ^= (uint32_t)p[i] << 8;
        for (int b = 0; b < 8; b++) r = r & 0x8000 ? ((r << 1) ^ 0x1021) & 0xffff : (r << 1) & 0xffff;
    }
    return r;
}

/* ---- one case ------------------------------------------------------------ */

struct want_area { uint32_t area, w, h; uint16_t crop[4], hs[7]; };
static const struct want_area AW[] = {
    { 0, 6064, 4040, { 8, 4, 6048, 4032 }, { 11, 6064, 4040, 6064, 4040, 0, 0 } },
    { 1, 6064, 4040, { 1040, 692, 3984, 2656 }, { 2, 6064, 4040, 4000, 2672, 1032, 684 } },
    { 4, 6064, 4040, { 8, 320, 6048, 3400 }, { 6, 6064, 4040, 6064, 3416, 0, 312 } },
    { 8, 6064, 4040, { 1016, 4, 4032, 4032 }, { 17, 6064, 4040, 4048, 4040, 1008, 0 } },
    { 1, 4000, 2672, { 8, 8, 3984, 2656 }, { 2, 6064, 4040, 4000, 2672, 1032, 684 } }, /* strip = DX window */
};
/* rate in 0.1 bpp, known f0F CRC bytes (0 = unknown) */
static const struct { uint32_t rate; uint8_t crc[2]; } TIERS[] = {
    { 10, { 0, 0 } }, { 15, { 0, 0 } }, { 20, { 0, 0 } }, { 25, { 0, 0 } }, { 30, { 0x97, 0x56 } },
    { 40, { 0xca, 0x23 } }, { 50, { 0x1c, 0xb3 } }, { 60, { 0x41, 0xd0 } }, { 70, { 0x74, 0x4b } },
};

static uint8_t out[NEF_OUT_CAP];
static uint8_t virt[0x80000];

static void run_case(int k, struct src *s, const struct want_area *a, uint32_t rate, const uint8_t *kcrc,
                     const uint16_t black_in[4], int has58, int has8c, uint32_t pv_bytes)
{
    make_chunk(s, has58, has8c);
    uint32_t raw = (uint32_t)(((uint64_t)rate * a->w * a->h / 80u) & ~511ull);
    uint32_t comp = (uint64_t)raw <= 30ull * a->w * a->h / 80u ? 13 : 14;
    struct nef_source src = { s->chunk.b, s->chunk.n, pv_bytes, raw, a->w, a->h,
                              { black_in[0], black_in[1], black_in[2], black_in[3] }, a->area };
    uint16_t black[4];
    for (int i = 0; i < 4; i++) black[i] = black_in[i] ? black_in[i] : 1008;
    struct nef_plan p;
    memset(out, 0xee, sizeof out);
    int rc = nef_build(out, NEF_OUT_CAP - 512u, &src, &p);
    ok(rc == 0, "nef_build returns 0", k);
    if (rc) return;
    uint32_t H = p.head_bytes;
    uint32_t L = p.strip_at;
    ok(H % 4 == 0 && H <= NEF_OUT_CAP - 512u && p.preview_at == H && p.preview_bytes == pv_bytes,
       "plan: 4B-aligned header only, preview follows head", k);
    ok(p.pad_bytes < 512u && H + pv_bytes + p.pad_bytes == L && L % 512 == 0 && p.file_bytes == L + raw,
       "plan: zero pad aligns strip_at to 512B, file_bytes = strip_at + raw", k);
    ok(p.thumb_bytes == THUMB_BYTES, "thumb_bytes = IFD1 thumbnail length", k);
    ok(out[H] == 0xee, "nothing written past head_bytes", k);

    /* Reassemble virtual NEF segments: seg0(header) + seg1(standalone VGA) + seg2(zero_pad) */
    ok(L <= sizeof virt, "virtual NEF fits test buffer", k);
    if (L > sizeof virt) return;
    uint8_t *pv_buf = malloc(pv_bytes);
    for (uint32_t i = 0; i < pv_bytes; i++) pv_buf[i] = s->pv[i % s->pv_bytes];
    pv_buf[0] = 0xff; pv_buf[1] = 0xd8;
    pv_buf[pv_bytes - 2] = 0xff; pv_buf[pv_bytes - 1] = 0xd9;
    memcpy(virt, out, H);
    memcpy(virt + H, pv_buf, pv_bytes);
    memset(virt + H + pv_bytes, 0, p.pad_bytes);
    ok(!memcmp(virt + p.preview_at, pv_buf, pv_bytes), "virtual NEF preview segment intact", k);
    int padz = 1;
    for (uint32_t i = p.preview_at + p.preview_bytes; i < L; i++) padz &= virt[i] == 0;
    ok(padz, "pad to strip is zero", k);

    /* TIFF + IFD0 */
    ok(!memcmp(virt, "II*\0", 4), "TIFF header II*", k);
    uint32_t i0 = g32(virt + 4);
    ok(ifd_sane(virt, L, 0, i0), "IFD0 ascending, values in bounds", k);
    ok(tag(virt, L, 0, i0, 0x010f).found && !memcmp(virt + tag(virt, L, 0, i0, 0x010f).pos, "NIKON CORPORATION", 18),
       "IFD0 Make kept", k);
    ok(tag(virt, L, 0, i0, 0x0110).found, "IFD0 Model kept", k);
    struct ent se = tag(virt, L, 0, i0, 0x014a);
    ok(se.found && se.type == 4 && se.count == 1, "IFD0 SubIFDs", k);
    uint32_t i1 = g32(virt + i0 + 2 + 12 * g16(virt + i0));
    struct ent t1 = tag(virt, L, 0, i1, 0x0201), t2 = tag(virt, L, 0, i1, 0x0202);
    ok(i1 && t1.found && t2.val == THUMB_BYTES && !memcmp(virt + t1.val, s->thumb, THUMB_BYTES), "IFD1 thumbnail intact", k);

    /* RAW SubIFD */
    uint32_t sub = se.val;
    ok(ifd_sane(virt, L, 0, sub) && g16(virt + sub) == 19, "RAW SubIFD 19 entries ascending", k);
    ok(tag(virt, L, 0, sub, 0x0100).val == a->w && tag(virt, L, 0, sub, 0x0101).val == a->h, "SubIFD width/height", k);
    ok(tag(virt, L, 0, sub, 0x0102).val == 14, "BitsPerSample 14", k);
    ok(tag(virt, L, 0, sub, 0x0103).val == 34713, "Compression 34713", k);
    ok(tag(virt, L, 0, sub, 0x0106).val == 32803, "Photometric CFA", k);
    ok(tag(virt, L, 0, sub, 0x0111).val == p.strip_at, "StripOffsets = strip_at", k);
    ok(tag(virt, L, 0, sub, 0x0116).val == a->h, "RowsPerStrip", k);
    ok(tag(virt, L, 0, sub, 0x0117).val == raw, "StripByteCounts = raw_bytes", k);
    struct ent r1 = tag(virt, L, 0, sub, 0x011a);
    ok(r1.found && g32(virt + r1.pos) == 300 && g32(virt + r1.pos + 4) == 1, "XResolution 300/1", k);
    struct ent cf = tag(virt, L, 0, sub, 0x828e);
    ok(cf.count == 4 && !memcmp(virt + cf.pos, "\0\1\1\2", 4), "CFA pattern RGGB", k);

    /* C7D5 */
    struct ent ce = tag(virt, L, 0, sub, 0xc7d5);
    ok(ce.found && ce.count == 912 && ce.val + 912 <= H, "C7D5 912 B", k);
    const uint8_t *c7 = virt + ce.val;
    ok(!memcmp(c7, "Nikon\0", 6) && !memcmp(c7 + 10, "II*\0", 4), "C7D5 header", k);
    uint32_t cb = ce.val + 10, cf0 = g32(c7 + 14), nf = g16(virt + cb + cf0), allcrc = 1;
    ok(nf == 14 && ifd_sane(virt, ce.val + 912, cb, cf0), "C7D5 14 fields ascending", k);
    for (uint32_t i = 0; i < nf; i++) {
        const uint8_t *e = virt + cb + cf0 + 2 + 12 * i;
        uint32_t c = g32(e + 4), v = cb + g32(e + 8);
        allcrc &= c > 4 && crc_ref(virt + v, c - 2) == g16(virt + v + c - 2);
    }
    ok(allcrc != 0, "C7D5 every field CRC-16 valid", k);
    struct ent f09 = tag(virt, L, cb, cf0, 0x09), f0a = tag(virt, L, cb, cf0, 0x0a), f0b = tag(virt, L, cb, cf0, 0x0b),
               f0d = tag(virt, L, cb, cf0, 0x0d), f0f = tag(virt, L, cb, cf0, 0x0f), f10 = tag(virt, L, cb, cf0, 0x10),
               f11 = tag(virt, L, cb, cf0, 0x11), f0e = tag(virt, L, cb, cf0, 0x0e);
    ok(f09.pos == ce.val + F09 && f0a.pos == ce.val + F0A && f0b.pos == ce.val + F0B && f0d.pos == ce.val + F0D &&
       f0f.pos == ce.val + F0F && f10.pos == ce.val + F10, "C7D5 patched-field offsets match the template", k);
    ok(f09.count == 36 && f0a.count == 14 && f0b.count == 14 && f0d.count == 8 && f0f.count == 14 && f10.count == 8,
       "C7D5 patched-field lengths", k);
    ok(!f0e.found, "C7D5 has no f0E (TicoRAW)", k);
    ok(!memcmp(virt + f09.pos, WB, 32), "C7D5 f09 = MN 0x0C WB", k);
    int bok = 1, cok = 1;
    for (int i = 0; i < 4; i++) {
        bok &= g16(virt + f0a.pos + 4 + 2 * i) == black[i];
        cok &= g16(virt + f0b.pos + 4 + 2 * i) == a->crop[i];
    }
    ok(bok, "C7D5 f0A black", k);
    ok(cok, "C7D5 f0B crop", k);
    ok(g16(virt + f0d.pos + 4) == comp, "C7D5 f0D NEFCompression 13/14", k);
    if (comp == 13) ok(!memcmp(virt + f0d.pos, "0100\x0d\x00\x33\x18", 8), "C7D5 f0D bytes (13)", k);
    else ok(!memcmp(virt + f0d.pos, "0100\x0e\x00\x60\x4d", 8), "C7D5 f0D bytes (14)", k);
    ok(g32(virt + f0f.pos + 4) == raw && g32(virt + f0f.pos + 8) == 1, "C7D5 f0F {raw_bytes, 1}", k);
    if ((kcrc[0] | kcrc[1]) && a->w == 6064 && a->h == 4040)
        ok(!memcmp(virt + f0f.pos + 12, kcrc, 2), "C7D5 f0F CRC = native FX value", k);
    if (a->w == 4000 && a->h == 2672 && rate == 30)
        ok(!memcmp(virt + f0f.pos + 12, "\xbe\x49", 2), "C7D5 f0F CRC = native DX HE value (be49)", k);
    if (a->w == 4000 && a->h == 2672 && rate == 50)
        ok(!memcmp(virt + f0f.pos + 12, "\xbb\x83", 2), "C7D5 f0F CRC = native DX HE* value (bb83)", k);
    ok(g16(virt + f10.pos + 4) == KELVIN, "C7D5 f10 kelvin", k);
    ok(!memcmp(virt + f11.pos, "0100\xc1\x0f\xc2\x28\xce\xf0\x54\x79", 12), "C7D5 f11 SDR", k);
    int same = 1;                                          /* everything else = template */
    for (uint32_t i = 0; i < 912; i++) {
        int patched = 0;
        for (int j = 0; j < 6; j++)
            patched |= i >= C7D5_PATCHED[j][0] && i < (uint32_t)C7D5_PATCHED[j][0] + C7D5_PATCHED[j][1];
        if (!patched) same &= c7[i] == C7D5_TEMPLATE[i];
    }
    ok(same, "C7D5 unpatched bytes = template", k);

    /* MakerNote */
    struct ent xe = tag(virt, L, 0, i0, 0x8769);
    struct ent mne = tag(virt, L, 0, xe.val, 0x927c);
    ok(mne.found && !memcmp(virt + mne.pos, "Nikon\0", 6), "Exif IFD -> MakerNote", k);
    uint32_t mb = mne.pos + 10, mf = g32(virt + mb + 4);
    ok(ifd_sane(virt, L, mb, mf), "MakerNote ascending, unique, values in bounds", k);
    struct ent m;
    m = tag(virt, L, mb, mf, 0x0001); ok(m.found && !memcmp(virt + m.pos, "0211", 4), "MN 0x01 kept", k);
    m = tag(virt, L, mb, mf, 0x0004); ok(m.type == 2 && m.count == 8 && !memcmp(virt + m.pos, "RAW    \0", 8), "MN 0x04 RAW", k);
    m = tag(virt, L, mb, mf, 0x000c); ok(m.count == 4 && !memcmp(virt + m.pos, WB, 32), "MN 0x0C kept", k);
    m = tag(virt, L, mb, mf, 0x001b);
    int hok = m.type == 3 && m.count == 7;
    for (int i = 0; i < 7 && hok; i++) hok &= g16(virt + m.pos + 2 * i) == a->hs[i];
    ok(hok, "MN 0x1B CropHiSpeed", k);
    m = tag(virt, L, mb, mf, 0x003d);
    bok = m.type == 3 && m.count == 4;
    for (int i = 0; i < 4 && bok; i++) bok &= g16(virt + m.pos + 2 * i) == black[i];
    ok(bok, "MN 0x3D black", k);
    m = tag(virt, L, mb, mf, 0x0044); ok(m.found && m.type == 3 && m.count == 1 && (m.val & 0xffff) == 0, "MN 0x44 = 0", k);
    m = tag(virt, L, mb, mf, 0x0045);
    cok = m.type == 3 && m.count == 4;
    for (int i = 0; i < 4 && cok; i++) cok &= g16(virt + m.pos + 2 * i) == a->crop[i];
    ok(cok, "MN 0x45 crop", k);
    m = tag(virt, L, mb, mf, 0x004f); ok((m.val & 0xffff) == KELVIN, "MN 0x4F kept", k);
    m = tag(virt, L, mb, mf, 0x0051);
    uint8_t n51[24] = { '0', '1', '0', '2', '0', '5', '0', '1', 0, 0, (uint8_t)comp, 0, 0, 0, 0, 0, 6 };
    ok(m.type == 7 && m.count == 24 && !memcmp(virt + m.pos, n51, 24), "MN 0x51 NEFInfo (NEFCompression)", k);
    m = tag(virt, L, mb, mf, 0x0058);
    ok(m.type == 7 && m.count == 12 && !memcmp(virt + m.pos, virt + f0f.pos, 12) && !memcmp(virt + m.pos, "0100", 4),
       has58 ? "MN 0x58 patched = f0F" : "MN 0x58 inserted = f0F", k);
    m = tag(virt, L, mb, mf, 0x008c);
    ok(m.type == 7 && m.count == 578 && !memcmp(virt + m.pos, has8c ? MN8C_HEAD : "I0\0", has8c ? 6 : 3) &&
       virt[m.pos + 577] == (has8c ? 0x5a : 0), has8c ? "MN 0x8C kept" : "MN 0x8C inserted", k);
    m = tag(virt, L, mb, mf, 0x00b6); ok(m.found && virt[m.pos] == 0xea, "MN 0xB6 kept", k);
    uint32_t nmn = g16(virt + mb + mf);
    ok(nmn == 13, "MakerNote = 7 camera tags (04 1B 44 replaced) + 11 3D 45 51 58 8C", k);

    /* PreviewIFD */
    m = tag(virt, L, mb, mf, 0x0011);
    ok(m.found && m.type == 4 && ifd_sane(virt, L, mb, m.val) && g16(virt + mb + m.val) == 7, "MN 0x11 PreviewIFD", k);
    ok(tag(virt, L, mb, m.val, 0x0103).val == 6, "PreviewIFD Compression 6", k);
    ok(mb + tag(virt, L, mb, m.val, 0x0201).val == p.preview_at &&
       tag(virt, L, mb, m.val, 0x0202).val == p.preview_bytes, "PreviewIFD -> zero-copy VGA preview", k);
    free(pv_buf);
}

int main(void)
{
    static struct src s;
    make_preview(&s);
    static const uint16_t B0[4] = { 0, 0, 0, 0 }, B1[4] = { 1000, 1001, 1002, 1003 };
    int k = 0;
    for (uint32_t ai = 0; ai < sizeof AW / sizeof AW[0]; ai++)
        for (uint32_t ti = 0; ti < sizeof TIERS / sizeof TIERS[0]; ti++)
            run_case(k++, &s, &AW[ai], TIERS[ti].rate, TIERS[ti].crc, (ti & 1) ? B1 : B0, (int)(ti & 1),
                     (int)(ti % 3 != 0), (ti % 3 == 0) ? 220000u : (ti & 1) ? s.pv_bytes : 152688u);

    /* Also check exact 512B alignment (pad_bytes == 0) */
    {
        make_chunk(&s, 0, 1);
        struct nef_source g0 = { s.chunk.b, s.chunk.n, 512u, 9186816u, 6064u, 4040u, { 0, 0, 0, 0 }, 0u };
        struct nef_plan p0;
        ok(nef_build(out, NEF_OUT_CAP - 512u, &g0, &p0) == 0, "probe head_bytes for pad==0 test", k);
        uint32_t exact_vga = 512u + (512u - (p0.head_bytes & 511u));
        if ((p0.head_bytes & 511u) == 0u) exact_vga = 512u;
        g0.vga_bytes = exact_vga;
        ok(nef_build(out, NEF_OUT_CAP - 512u, &g0, &p0) == 0 && p0.pad_bytes == 0u &&
           p0.head_bytes + exact_vga == p0.strip_at, "pad_bytes == 0 when head+vga is 512B-aligned", k);
    }

    /* errors */
    make_chunk(&s, 0, 1);
    struct nef_source g = { s.chunk.b, s.chunk.n, s.pv_bytes, 9186816, 6064, 4040, { 0, 0, 0, 0 }, 0 };
    struct nef_source e;
    struct nef_plan p;
    ok(nef_build(out, NEF_OUT_CAP - 512u, &g, &p) == 0, "good source builds", k);
    w32(s.chunk.b + 12 + 8 + 2 + 4 * 12, 0);               /* clear IFD0's next-IFD pointer */
    ok(nef_build(out, NEF_OUT_CAP - 512u, &g, &p) == 0 && p.thumb_bytes == 0, "no IFD1 -> thumb_bytes 0", k);
    make_chunk(&s, 0, 1);
    ok(nef_build(0, NEF_OUT_CAP - 512u, &g, &p) == -1, "NULL out -> -1", k);
    e = g; e.area = 2; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -1, "unknown area -> -1", k);
    e = g; e.raw_bytes = 0; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -1, "raw_bytes 0 -> -1", k);
    e = g; e.width = 3000; e.area = 1; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -1, "DX window outside strip -> -1", k);
    e = g; e.exif = s.pv; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -2, "no Exif -> -2", k);
    e = g; e.vga_bytes = 0; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -3, "vga_bytes 0 -> -3", k);
    e = g; e.vga_bytes = 3; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -3, "vga_bytes < 4 -> -3", k);
    e = g; e.vga_bytes = (4u << 20) + 1u; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -3, "vga_bytes > 4 MiB -> -3", k);
    e = g; ok(nef_build(out, 0x400, &e, &p) == -4, "cap too small -> -4", k);
    e = g; e.raw_bytes = 0xffffffffu; ok(nef_build(out, NEF_OUT_CAP - 512u, &e, &p) == -4, "file_bytes overflow -> -4", k);

    /* every truncation of the chunk and of the MakerNote: never reads past exif_bytes (run under ASan) */
    int trunc_ok = 1;
    for (uint32_t n = 0; n <= s.chunk.n; n++) {
        uint8_t *cut = malloc(n ? n : 1);
        memcpy(cut, s.chunk.b, n);
        e = g; e.exif = cut; e.exif_bytes = n;
        int rc = nef_build(out, NEF_OUT_CAP - 512u, &e, &p);
        trunc_ok &= rc == 0 || rc == -2;
        free(cut);
    }
    ok(trunc_ok, "truncated chunks -> 0 or -2", k);
    int junk_ok = 1;                                      /* random bytes in the MakerNote directory */
    srand(1);
    for (int it = 0; it < 2000; it++) {
        make_chunk(&s, it & 1, 1);
        uint8_t *cut = malloc(s.chunk.n);
        memcpy(cut, s.chunk.b, s.chunk.n);
        for (int j = 0; j < 4; j++) cut[12 + (uint32_t)rand() % 400u] = (uint8_t)rand();
        e = g; e.exif = cut; e.exif_bytes = s.chunk.n;
        int rc = nef_build(out, NEF_OUT_CAP - 512u, &e, &p);
        junk_ok &= rc == 0 || rc == -2;
        free(cut);
    }
    ok(junk_ok, "corrupted Exif -> 0 or -2, no crash", k);

    free(s.pv);
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "ok", checks, fails);
    return fails != 0;
}
