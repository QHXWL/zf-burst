<p align="right"><b>English</b> | <a href="README.zh-CN.md">简体中文</a></p>

# zf-burst — RAW at 14, 15 or 16 fps in continuous H (extended) on the Nikon Zf

A [Fenestra](https://github.com/WonderLantern/Fenestra) `.wlm` module for the **Nikon Zf, firmware C 3.01**
(module file `zf-burst.wlm`, module id `zf-burst`).

In continuous H (extended), shown as **H+** below, the Zf shoots JPEG and HEIF at 14 fps but NEF (RAW) and NEF + JPEG/HEIF at
only 11 fps. With this module, H+ shoots NEF at the JPEG rate, **14 fps** with the mechanical or electronic front-curtain shutter,
and optionally at **15 or 16 fps**.

| Release mode | NEF (RAW), NEF + JPEG/HEIF, stock | with zf-burst |
|---|---|---|
| H+, mechanical or electronic front-curtain shutter | 11 fps, 14-bit NEF | **14 fps** (or **15 / 16 fps** with *H+ speed*), 12-bit NEF |
| H+, electronic shutter (silent mode) | 8.3 fps, 14-bit NEF | 12-bit NEF; rate not measured (JPEG: 15 fps) |
| every other release mode (S, CL, CH, C15, C30, self-timer) | as stock, 14-bit NEF | unchanged, 14-bit NEF |

*H+ speed* also applies to JPEG / HEIF in H+.

Measured on a Zf, mechanical shutter, 12-bit NEF, frame rate from the files' sub-second capture times:

| *H+ speed* | 1/500 s | 1/2000 s |
|---|---|---|
| 14 fps (stock) | 13.8–14.0 fps | 14.2 fps |
| 15 fps | 15.0–15.2 fps | — |
| 16 fps | 16.1 fps | 16.0 fps |

The camera does not go faster than about 16.4 fps (1/500 s) or 16.8 fps (1/2000 s): intervals shorter than 62 ms were tested and
all ran at that limit, so they are not offered. Slow shutter speeds lower every rate, because the exposure adds to each frame
(at 1/125 s every setting gave about 13 fps).

**The trade-offs:** NEF files taken in H+ are 12-bit instead of 14-bit, with slightly less tonal depth in deep shadows (other
release modes keep 14-bit NEF). 15 and 16 fps run the mechanical shutter faster than Nikon's rated 14 fps: more shutter wear,
and frame integrity at those rates was only checked on a few bursts.

> [!WARNING]
> Firmware modules run with full privileges inside the camera firmware. A fault can freeze or
> crash the camera, corrupt a memory card, or require removing the battery. You use it at your
> own risk; see [Disclaimer](#disclaimer).

## How it works

RAW H+ is slower because the Zf records NEF at 14 bit, and reading the sensor out at 14 bit takes longer. The firmware has a
12/14-bit RAW setting (`RawAdBits`), but the Zf menus don't show it, so it always stays at 14 bit. Set to 12 bit, NEF in H+
reaches the JPEG rate.

The module watches the release mode. While H+ is selected, it sets that setting to 12-bit; in every other release mode, and
when Fenestra stops the module, it sets it back to 14-bit. It changes nothing else: no hooks, no patched code, no memory
writes of its own. It reads and writes the setting through the firmware's own settings functions, the same ones
Fenestra's photo-tools module uses.

*H+ speed* (off by default): the firmware paces H+ from a small table of frame intervals, 71 ms (14 fps) for 12-bit. The module
sets that entry to 66 ms (15 fps) or 62 ms (16 fps) while it runs and puts the stock value back when Fenestra stops it. The table
is in RAM, so the camera starts stock without the module.

Details and addresses: [docs/h-plus-raw.md](docs/h-plus-raw.md).

## Requirements

- Nikon Zf with firmware **C 3.01**.
- Fenestra from [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra), version
  `v0.1.0-2-g67ca45f` (commit [`67ca45f`](https://github.com/WonderLantern/Fenestra/commit/67ca45f4a6d49a095ddf7ddb1dccd5954a56c780)), target `zf-c301`.
- An exFAT memory card with the `FENESTRA` folder Fenestra uses.

The module checks the firmware before it changes anything. It reads the three code locations it depends on (the settings
get/set functions and the code that keeps the release mode) and only proceeds if each holds the expected C 3.01
instructions. Otherwise its page shows "Wrong firmware, inactive" and the camera is left untouched. Before it writes the
interval table it checks every word it would change: each must hold the stock value or one of the module's own values,
otherwise the table is left alone.

[zf-topscreen](https://github.com/QHXWL/zf-topscreen) v0.4.0 and later shows the rate zf-burst sets (`14`, `15`, `16`) in
its *Burst speed* mode.

## Install

1. Download `zf-burst.wlm` from the [Releases](../../releases) page (or build it, below).
2. Copy it to `FENESTRA/zf-burst.wlm` on the card.
   On macOS copy without extended attributes and remove AppleDouble files. Fenestra treats a
   `._zf-burst.wlm` file as a module and refuses to load modules if one is present:
   ```sh
   COPYFILE_DISABLE=1 cp -X zf-burst.wlm "/Volumes/<card>/FENESTRA/"
   find "/Volumes/<card>/FENESTRA" -name '._*' -delete
   ```
3. Start Fenestra on the camera as usual. Select H+ and check the **Now** row (below).

To disable it, rename the file to `zf-burst.wlm.disabled` or use Fenestra's module manager.

## Menu

Page **Burst speed** in the Fenestra menu (menu text on the camera is in English):

- **H+ RAW 12-bit**: `On (12-bit, 14 fps)` (default) or `Off (14-bit, 11 fps)`. With `Off` the module keeps NEF at 14-bit in
  every release mode.
- **H+ speed**: `14 fps (stock)` (default), `15 fps (66 ms)` or `16 fps (62 ms)`, the 12-bit H+ frame interval for the
  mechanical, electronic front-curtain and electronic shutter. The 14-bit interval (11 fps) is not changed.
- **Now**: whether H+ is selected, the NEF bit depth the camera will use and the 12-bit H+ interval, for example
  `H+, 12-bit, 62 ms` or `not H+, 14-bit, 71 ms`. An error text appears here if something is missing (for example
  "Wrong firmware, inactive"); `table --` means the interval table could not be checked, so *H+ speed* is greyed out.

The module keeps checking the release mode while Fenestra runs and changes the bit depth after you switch into or out of H+.
Before a burst, the **Now** row tells you which bit depth the camera will use.

The choice is remembered across power-off in one small file, `FENESTRA/zfbs.sel` (text `zf-burst h=1 s=2`; `h` 1 = 12-bit
on, 0 = off; `s` 0 / 1 / 2 = 14 / 15 / 16 fps), rewritten on each change. Fenestra's card access can only create files, so
the module deletes the old file first with the camera's own card delete function. Versions up to v0.2.0 created a new
`zfbsNNNN.sel` for every change: at the first start of this version the newest of those is applied and saved as `zfbs.sel`,
and the numbered files are deleted.

**Power-off while in H+:** the bit depth is a camera setting, and the camera may store it when it is switched off. If the
camera is switched off in H+ and later started without Fenestra (or with this module disabled), NEF may stay 12-bit in every
release mode. Starting Fenestra with the module once sets it back. To be sure, switch away from H+ before you power off or
disable the module.

## Build

Build with the Fenestra version above, an AArch64 cross compiler and GNU binutils for AArch64
(2.42 reproduces the released `.wlm`).

```sh
# in the Fenestra checkout
mkdir -p modules/zf-burst && cp /path/to/zf-burst/src/module.c modules/zf-burst/
python3 host/build_sdk_module.py modules/zf-burst/module.c \
    --id zf-burst --target zf-c301 --optimize s --output-dir build/zf-burst
```

The decision logic (which release-mode values count as H+, the bit depth asked for, the interval words written and accepted,
the save file, the status text, and that every text is drawable in all camera languages) has a host unit test that needs no
camera or emulator:

```sh
cc -std=c11 -w -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
```

## Test status

| Check | Result |
|---|---|
| Preflight words match the C 3.01 firmware (stock EG and two Fenestra link81 cores) | passed |
| `.wlm` package validation for `zf-c301`; the release `.wlm` is reproduced byte-for-byte by Fenestra's `build_sdk_module.py` | passed |
| Host unit test `tests/test_logic.c`: H+ detection; bit depth for H+ / CH / CL / S / C15 / C30 / unread values, option on / off, stopping; interval words for 14 / 15 / 16 fps, accepted and foreign words; save file name, parser and format; remove paths and migration from numbered files; status text; all texts drawable in every UI language and at most 27 characters | passed |
| zf-qemu on the link81 Fenestra firmware, H+ selected: after Fenestra activation the capture's bit-depth flag (`0x0A03CD91A8`) changed from 1 (14-bit) to 0 (12-bit) and stayed 0; without the module it stayed 1 | passed |
| zf-qemu, wrong firmware (one preflight value changed in a test build): the module stays inactive and the bit-depth flag stays 1 | passed |
| zf-qemu, saved choice 16 fps: the three 12-bit H+ interval words became 62 ms, the 14-bit words stayed 89 / 89 / 120 ms, bit-depth flag 0 | passed |
| zf-qemu, v0.3.0 one save file: five numbered `zfbs0000…0004.sel` (newest 16 fps) → 16 fps applied, card afterwards holds only `ZFBS.SEL` (`h=1 s=2`); with `zfbs.sel` (15 fps) plus numbered files → `zfbs.sel` wins (66 ms), numbered files deleted, `zfbs.sel` unchanged; a test build that rewrites `zfbs.sel` at start deleted and recreated it | passed |
| Nikon Zf C 3.01 with Fenestra (real camera), mechanical shutter: NEF in H+ at 13.8–14.0 / 15.0–15.2 / 16.1 fps (1/500 s) for 14 / 15 / 16 fps, and 14.2 / 16.0 fps (1/2000 s) for 14 / 16 fps; intervals of 58–50 ms all stopped at 16.4 fps (1/500 s) and 16.8 fps (1/2000 s) | passed |

Not measured: the H+ rate with the electronic shutter, the 15 / 16 fps rates with the electronic front-curtain shutter, and how
long a burst lasts before the buffer fills (this depends on the card).

## Disclaimer

This is an unofficial, independent project. It is **not affiliated with, authorised, or endorsed
by Nikon Corporation** or by the Fenestra / WonderLantern authors. "Nikon" and "Zf" are trademarks
of their owners and are used only to describe compatibility.

This repository contains no Nikon firmware, no decrypted or modified firmware images, and no
Nikon code; it contains only original source code, a few instruction words and addresses needed
to verify the firmware, and documentation. You must supply your own camera and firmware.

The software is provided **as is, without warranty of any kind**. Modifying camera firmware
behaviour can void your warranty, damage data, or make the camera malfunction. You are solely
responsible for any use. Do not use it on a camera you cannot afford to have fail.

## License

[CC BY-NC-SA 4.0](LICENSE), the same license as Fenestra, with the
[commercial photography permission](EXCEPTIONS.md) that Fenestra also applies: you may use the module
for paid photo and video work with your own cameras, but you may not sell it or charge for
installing it. See [NOTICE.md](NOTICE.md).
