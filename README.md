<p align="right"><b>English</b> | <a href="README.zh-CN.md">简体中文</a></p>

# zf-burst — H+ 14–16 fps RAW and C15/C30 RAW + Pre-capture on the Nikon Zf

A [Fenestra](https://github.com/WonderLantern/Fenestra) `.wlm` module for the **Nikon Zf, firmware C 3.01**
(module file `zf-burst.wlm`, module id `zf-burst`).

`zf-burst` v0.4 provides two independent capabilities on the Nikon Zf:

1. **H+ (continuous H extended):** shoots NEF (RAW) and NEF + JPEG/HEIF at the JPEG rate, **14 fps** with the mechanical or
   electronic front-curtain shutter, and optionally at **15 or 16 fps**.
2. **C15 / C30 high-speed frame capture (HSFC, off by default):** unlocks **NEF (RAW)** and **NEF + JPEG** (L size, camera
   grade and `★`) in C15 and C30 — both with **Pre-release capture (0.1–1.0 s in 0.1 s steps)** and with pre-capture off —
   supports **FX and DX**, all four **two-card roles** (Overflow, Backup, RAW primary + JPEG secondary, JPEG + JPEG),
   selectable **TicoRAW compression (2.0–7.0 bpp or follow camera)**, and **15 / 20 / 25 / 30 fps** pacing with live
   **C20 / C25** labels and icons.

| Release mode | Stock Nikon Zf | with `zf-burst` |
|---|---|---|
| **H+**, mechanical / EFCS | 11 fps, 14-bit NEF | **14 fps** (or **15 / 16 fps** with *H+ speed*), 12-bit NEF |
| **H+**, electronic shutter (silent) | 8.3 fps, 14-bit NEF | 12-bit NEF; rate not measured (JPEG: 15 fps) |
| **C15 / C30** (*C15 + C30 mod* on) | 15 / 30 fps, JPEG/HEIF only, d3 `0.3 / 0.5 / 1.0 s` | **15 / 20 / 25 / 30 fps**, **RAW / RAW+JPEG / JPEG**, **0.1–1.0 s** pre-capture (or **Off**), FX + DX, 2-card roles |
| Every other release mode (S, CL, CH, self-timer) | as stock, 14-bit NEF | unchanged, 14-bit NEF |

*H+ speed* also applies to JPEG / HEIF in H+.

Measured on a Zf (H+, mechanical shutter, 12-bit NEF, frame rate from the files' sub-second capture times):

| *H+ speed* | 1/500 s | 1/2000 s |
|---|---|---|
| 14 fps (stock) | 13.8–14.0 fps | 14.2 fps |
| 15 fps | 15.0–15.2 fps | — |
| 16 fps | 16.1 fps | 16.0 fps |

The camera does not go faster than about 16.4 fps (1/500 s) or 16.8 fps (1/2000 s) in H+: intervals shorter than 62 ms were
tested and all ran at that limit, so they are not offered. Slow shutter speeds lower every rate because exposure adds to each
frame (at 1/125 s every H+ setting gave about 13 fps).

### Trade-offs & limits

- **H+ 12-bit & overclock:** NEF files taken in H+ are 12-bit instead of 14-bit, with slightly less tonal depth in deep shadows
  (other release modes keep 14-bit NEF). 15 and 16 fps run the mechanical shutter faster than Nikon's rated 14 fps (more shutter
  wear).
- **C15/C30 12-bit readout in 14-bit TicoRAW NEF:** the Zf's high-speed sensor lane reads out at 12-bit (`6064×4040`) and feeds
  Nikon's TicoRAW encoder. Output NEFs are written in Nikon's 14-bit TicoRAW container (`BitsPerSample = 14`, black level
  `1008`, `Compression = 34713`) so exposure and rendering match native Zf TicoRAW NEFs.
- **TicoRAW compression:** true Lossless RAW is not physically supported on the high-speed lane. In *Follow camera* mode,
  camera *Lossless* maps to **HE★ (5.0 bpp)**; *HE* (3.0 bpp, 225 ring frames) and *HE★* (5.0 bpp, 112 frames) follow the
  camera directly, and the module also offers **2.0, 4.0, 6.0 (112 frames), and 7.0 bpp (90 frames)** overrides.
- **JPEG size, image area, and HLG in C15/C30:** companion JPEG size is fixed at **L** (grade Fine/Normal/Basic and `★` follow
  the camera). **FX** (`6048×4032`) and **DX** (`3984×2656`) are supported; **16:9** and **1:1** remain unavailable in C15/C30.
  In **HLG** tone mode (`Still tone mode = HLG`), the RAW path is refused and stock `.HIF` is written.

> [!WARNING]
> Firmware modules run with full privileges inside the camera firmware. A fault can freeze or
> crash the camera, corrupt a memory card, or require removing the battery. You use it at your
> own risk; see [Disclaimer](#disclaimer).

## How it works

- **H+ (`docs/h-plus-raw.md`):** watches the release mode and sets the hidden `RawAdBits` setting (`0x0600040A`) to 12-bit only
  while H+ is selected (and back to 14-bit everywhere else — never 0 in C15/C30). *H+ speed* updates the 12-bit CH-extended
  interval words in RAM (`0x0A02B71FD0`) to 66 ms (15 fps) or 62 ms (16 fps).
- **C15 / C30 (`docs/hsfc-precapture.md`):** stock C15/C30 already encodes every frame into DRAM Pool `0x3E` as TicoRAW before
  generating the JPEG. When *C15 + C30 mod* is enabled, `zf-burst` installs its EL1 payload into two 12 KiB DRAM caves
  (`0x4126D000` and `0x41274000`, state block in `core.memory`), retains the encoded TicoRAW slot across JPEG encode, wraps it
  with a native-compatible NEF header and 640×424 preview, registers it through the camera's own DCF API on one or two cards,
  and optionally adjusts sensor pacing (`15 / 20 / 25 / 30 fps`), pre-/post-release counts, and `C20` / `C25` labels and icons.
  Selecting **`Off (stock)`** disarms immediately, waits for two quiet polls (≥ 200 ms apart) on the 9-point HSFC busy guard,
  and restores every `.text` word, `.data` pointer, `.data` word, and `d3` setting back to stock.

Details and addresses: [docs/h-plus-raw.md](docs/h-plus-raw.md) and [docs/hsfc-precapture.md](docs/hsfc-precapture.md).

## Requirements

- Nikon Zf with firmware **C 3.01**.
- Fenestra from [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra), version
  `v0.1.0-2-g67ca45f` (commit [`67ca45f`](https://github.com/WonderLantern/Fenestra/commit/67ca45f4a6d49a095ddf7ddb1dccd5954a56c780)), target `zf-c301`.
- An exFAT memory card with the `FENESTRA` folder Fenestra uses.

Before changing anything, the module verifies all firmware preflight words (8 core words, the H+ interval table, and — for
HSFC — Cave A/B translations and all 18 `.text` hook words, 17 `.data` pointers, and 6 `.data` words). Any mismatch leaves the
affected subsystem inactive and untouched.

**Coexistence:** Caves A (`0x4126D000`) and B (`0x41274000`) use unused, zero-filled pages of DRAM-backed code and are disjoint
from [zf-topscreen](https://github.com/QHXWL/zf-topscreen) (`0x4127E000`). `zf-topscreen` v0.4.0+ shows the H+ rate `zf-burst`
sets (`14`, `15`, `16`) in its *Burst speed* mode.

## Install

1. Download `zf-burst.wlm` from the [Releases](../../releases) page (or build it, below).
2. Copy it to `FENESTRA/zf-burst.wlm` on the card.
   On macOS copy without extended attributes and remove AppleDouble files. Fenestra treats a
   `._zf-burst.wlm` file as a module and refuses to load modules if one is present:
   ```sh
   COPYFILE_DISABLE=1 cp -X zf-burst.wlm "/Volumes/<card>/FENESTRA/"
   find "/Volumes/<card>/FENESTRA" -name '._*' -delete
   ```
3. Start Fenestra on the camera as usual. H+ 12-bit RAW is enabled by default; C15/C30 mod starts **Off (stock)** until you
   enable it in the menu.

To disable the module completely, first switch *C15 + C30 mod* to `Off (stock)`, then rename the file to
`zf-burst.wlm.disabled` or use Fenestra's module manager.

## Menu

Page **Burst + Pre-capture** in the Fenestra menu (menu text on the camera is in English):

- **H+ RAW 12-bit**: `On (12-bit, 14 fps)` (default) or `Off (14-bit, 11 fps)`.
- **H+ speed**: `14 fps (stock)` (default), `15 fps (66 ms)`, or `16 fps (62 ms)` for 12-bit H+.
- **C15 + C30 mod**: `Off (stock)` (default) or `On (RAW, speed, precap)` — enables RAW / RAW+JPEG (following the camera's
  *Image quality* setting), C20/C25 pacing, and custom pre-/post-capture together. Selecting `Off (stock)` cleanly disarms and
  restores all firmware hooks and `d3` settings.
- **C15 speed**: `15 fps (stock)` (default), `20 fps (C20)`, or `25 fps (C25)`.
- **C30 speed**: `30 fps (stock)` (default), `25 fps (C25)`, or `20 fps (C20)`.
- **RAW compression**: `Follow camera` (default; maps HE → 3.0 bpp, HE★ & Lossless → 5.0 bpp), or fixed `2.0 bpp`, `HE 3.0 bpp`,
  `4.0 bpp`, `HE* 5.0 bpp`, `6.0 bpp`, `7.0 bpp`. When overridden, Photo Shooting → *RAW recording* is greyed out in C15/C30.
- **Pre-capture**: `Stock (d3)` (default), `Off (0 s)` (full-press RAW bursts without pre-release buffering), or
  `On (0.1-1.0 s)`. When not `Stock (d3)`, Custom Setting `d3` is greyed out and the Live View/EVF badge is kept in sync.
- **Pre-cap -0.1 s** / **Pre-cap +0.1 s**: adjusts the pre-capture window from `0.1 s` to `1.0 s` and shows the active frame
  counts for the C15 and C30 slots (e.g. `0.5 s (10f / 15f)`).
- **Post-release**: `Camera d3` (default), `Max`, `1 s`, `2 s`, or `3 s` (controls `d3` post-release burst while `d3` is greyed
  out, scaled to the active fps).
- **Now**: live status line showing the active mode, bit depth/interval (in H+), active C15/C30 mode/frames (`C20 RAW 10f live`),
  or active guard notices (`HLG: RAW off, HEIF only`, `16:9/1:1 off in C15/C30`, `C15/C30: JPG/HEIF is L`).

Settings are saved across power-off in one small file, `FENESTRA/zfbs.sel`, backward-compatible with v0.1–v0.3:

```text
zf-burst h=1 s=0 m=0 c=0 k=0 b=0 p=0 t=5 r=0 d=9 o=9
```

(`h` H+ 12-bit, `s` H+ speed, `m` C15+C30 mod, `c` C15 speed, `k` C30 speed, `b` RAW compression, `p` pre-capture mode,
`t` tenths 1..10, `r` post-release, `d`/`o` saved stock `d3` pre-/post-release values `0..3` or `9` unset). Legacy
`zfbsNNNN.sel` files from v0.1–v0.2 are automatically migrated and removed.

**Power-off while in H+:** the bit depth is a camera setting, and the camera may store it when switched off. Switch away from H+
before powering off or disabling the module so stock boots remain 14-bit.

## Build & test

Build with the Fenestra version above, GCC 13 for AArch64, and GNU binutils 2.42+ for AArch64.

```sh
# 1. Verify or regenerate the C20/C25 PNG icons & EL1 payload header (committed; --eg checks hook sites against your own EG)
python3 tools/generate_icons.py --check
python3 tools/generate_payload.py --check --eg /path/to/zf-c301.eg.bin

# 2. Build zf-burst.wlm inside the Fenestra checkout
mkdir -p modules/zf-burst && cp -R /path/to/zf-burst/src modules/zf-burst/src
python3 host/build_sdk_module.py modules/zf-burst/src/module.c \
    --id zf-burst --target zf-c301 --optimize s --output-dir build/zf-burst
```

`--eg` takes a decrypted Zf C 3.01 EG payload that you extracted from your own firmware; no Nikon firmware is included here.

Host unit tests (no camera or emulator required):

```sh
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I src/payload -o test_nef tests/test_nef.c && ./test_nef
python3 tests/test_icons.py
```

## Test status

| Check | Result |
|---|---|
| Preflight, all 18 `.text` hook words, 17 `.data` pointers, 6 `.data` words, and zeroed Caves A/B verified against stock C 3.01 EG and Fenestra `link81` | passed |
| `.wlm` package validation for `zf-c301` (`relocations = 0`, `entry_abi = 1`) | passed |
| Host unit test `tests/test_logic.c` (107 checks under ASan/UBSan): H+ & HSFC logic, alignment & cave disjointness, 15/20/25/30 fps pre/post counts, dual-card `two_lists` / Role 0–3 dispatch, `zfbs.sel` round-trip, cold-boot reload & legacy migration, live NEF/error counter formatting & CJK-safe UI validation, full simulated IPC boot/arm/busy-holdoff/200 ms quiet-gap restore/live-hook restart/foreign-word rejection | passed |
| Host unit test `tests/test_nef.c` (2,648 checks under ASan/UBSan): zero-copy standalone VGA segment layout, FX/DX/16:9/1:1 crops, 1.0–7.0 bpp TicoRAW tiers, C7D5 CRCs, MakerNote merge, PreviewIFD, truncation & corruption fuzzing | passed |
| Host unit test `tests/test_icons.py` (4/4): analytic-geometry 72×36, 64×32, 68×36 8-bit grayscale PNG structure & reproducibility | passed |
| `zf-qemu` v0.4 + `zf-topscreen` coexistence (`link81` Fenestra): boot (stock) → activate (`m=0`, Caves A & B staged, `armed=0`, all 35 sites + 6 `.data` words stock, `zf-topscreen` live) → `C15 + C30 mod = On` + `C15 speed = C20` (all 35 sites patched, `armed=1`, `0x0A02AE777C = 30`, `0x7022` icons) → `Off (stock)` (all 35 sites + 6 `.data` words restored to stock, `zf-topscreen` intact, `ZFBS.SEL` persisted, 0 serial faults) | passed |
| Nikon Zf C 3.01 real camera — H+ 12-bit RAW at 14 / 15 / 16 fps (mechanical shutter) | passed (v0.2–v0.3) |
| Nikon Zf C 3.01 real camera — C15 / C20 / C25 / C30 live `.NEF` + Fine★ `.JPG`, 0.5 s pre-capture, 98-frame continuous RAW burst, 2-card Role 2 (307/307 `.NEF` decoded, 140/140 Fine★ `.JPG` + VGA/FHD valid), and `ZFBS.SEL` persistence | passed (v0.4.0) |

Not yet measured on a real camera: H+ rate with the electronic shutter, 15 / 16 fps with EFCS, DX/16:9/1:1 crops in HSFC, and HE★ / 6.0 / 7.0 bpp tiers on-camera (all verified in `test_nef.c` and `zf-qemu`).

## Disclaimer

This is an unofficial, independent project. It is **not affiliated with, authorised, or endorsed
by Nikon Corporation** or by the Fenestra / WonderLantern authors. "Nikon" and "Zf" are trademarks
of their owners and are used only to describe compatibility.

This repository contains no Nikon firmware, no decrypted or modified firmware images, and no
Nikon code; it contains only original source code, the minimal instruction words and addresses
needed to verify the hook sites, a minimal `0xC7D5` NEF metadata template, and documentation. You
must supply your own camera and firmware.

The software is provided **as is, without warranty of any kind**. Modifying camera firmware
behaviour can void your warranty, damage data, or make the camera malfunction. You are solely
responsible for any use. Do not use it on a camera you cannot afford to have fail.

## License

[CC BY-NC-SA 4.0](LICENSE), the same license as Fenestra, with the
[commercial photography permission](EXCEPTIONS.md) that Fenestra also applies: you may use the module
for paid photo and video work with your own cameras, but you may not sell it or charge for
installing it. See [NOTICE.md](NOTICE.md).
