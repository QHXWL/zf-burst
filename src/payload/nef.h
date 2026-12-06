/* zf-burst: NEF header for one high-speed-frame-capture (HSFC) RAW frame.
 *
 * Freestanding (no libc, no globals, no heap). The NEF file is assembled from
 * zero-copy segments:
 *     out[0 .. head_bytes)    TIFF/Exif/C7D5/MakerNote/PreviewIFD header (4-byte aligned)
 *     vga preview             vga_bytes of standalone 640x424 JPEG (Pool 0x3D)
 *     zero pad                pad_bytes (0..511) to align raw strip to 512 bytes
 *     raw strip               raw_bytes of TicoRAW (Pool 0x3E)
 *
 * The header keeps the frame JPEG's Exif block byte for byte (so every offset in
 * it stays valid, IFD1 thumbnail included) and adds a new IFD0 (+SubIFD), the
 * RAW SubIFD, the 0xC7D5 block, a new MakerNote directory and a PreviewIFD.
 *
 * Tags per frame: BitsPerSample 14, Compression 34713, StripByteCounts = raw_bytes,
 * C7D5 f0D / MN 0x51 NEFCompression 13 (<= 3.0 bpp) or 14, C7D5 f0F / MN 0x58
 * {raw_bytes, 1}, black MN 0x3D / f0A, crop MN 0x45 / f0B and MN 0x1B for the
 * FX, DX, 16:9 and 1:1 image areas, MN 0x04 "RAW", MN 0x44 0, MN 0x8C. SDR only.
 */
#ifndef ZF_NEF_H
#define ZF_NEF_H

#include <stdint.h>

#define NEF_OUT_CAP 0x30000u

struct nef_source {
    const uint8_t *exif;    uint32_t exif_bytes;    /* frame JPEG header chunk from SOI; holds APP1 Exif (+MakerNote) */
    uint32_t vga_bytes;                             /* standalone 640x424 preview JPEG byte length (zero-copy segment) */
    uint32_t raw_bytes;                             /* TENC strip bytes */
    uint32_t width, height;                         /* strip dims (E+0x38/0x3A), 6064x4040 in HSFC */
    uint16_t black[4];                              /* M+0x2B4..; 0 means 1008 */
    uint32_t area;                                  /* M+0x26C: 0 FX, 1 DX, 4 16:9, 8 1:1 */
};

struct nef_plan {
    uint32_t head_bytes;    /* bytes written to out[] (4-byte aligned) = preview_at */
    uint32_t preview_at, preview_bytes, pad_bytes, strip_at;
    uint32_t file_bytes;    /* strip_at + raw_bytes */
    uint32_t thumb_bytes;   /* IFD1 JPEG thumbnail length, 0 if none */
};

/* 0 ok; -1 bad arguments / unknown area; -2 no usable Exif or MakerNote;
 * -3 bad preview length; -4 does not fit in cap. */
int nef_build(uint8_t *out, uint32_t cap, const struct nef_source *s, struct nef_plan *p);

#endif
