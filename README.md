<p align="right"><b>English</b> | <a href="README.zh-CN.md">简体中文</a></p>

# zf-burst — RAW at 14 fps in continuous H (extended) on the Nikon Zf

A [Fenestra](https://github.com/WonderLantern/Fenestra) `.wlm` module for the **Nikon Zf, firmware C 3.01**
(module file `zf-burst.wlm`, module id `zf-burst`).

In continuous H (extended), shown as **H+** below, the Zf shoots JPEG and HEIF at 14 fps but NEF (RAW) and NEF + JPEG/HEIF at
only 11 fps. With this module, H+ shoots NEF at the JPEG rate, **14 fps** with the mechanical or electronic front-curtain shutter.

| Release mode | NEF (RAW), NEF + JPEG/HEIF, stock | with zf-burst |
|---|---|---|
| H+, mechanical or electronic front-curtain shutter | 11 fps, 14-bit NEF | **14 fps, 12-bit NEF** |
| H+, electronic shutter (silent mode) | 8.3 fps, 14-bit NEF | 12-bit NEF; rate not measured (JPEG: 15 fps) |
| every other release mode (S, CL, CH, C15, C30, self-timer) | as stock, 14-bit NEF | unchanged, 14-bit NEF |

**The trade-off: NEF files taken in H+ are 12-bit instead of 14-bit**, with slightly less tonal depth in deep shadows. In
other release modes NEF stays 14-bit.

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

Details and addresses: [docs/h-plus-raw.md](docs/h-plus-raw.md).

## Requirements

- Nikon Zf with firmware **C 3.01**.
- Fenestra from [WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra), version
  `v0.1.0-2-g67ca45f` (commit [`67ca45f`](https://github.com/WonderLantern/Fenestra/commit/67ca45f4a6d49a095ddf7ddb1dccd5954a56c780)), target `zf-c301`.
- An exFAT memory card with the `FENESTRA` folder Fenestra uses.

The module checks the firmware before it changes anything. It reads the three code locations it depends on (the settings
get/set functions and the code that keeps the release mode) and only proceeds if each holds the expected C 3.01
instructions. Otherwise its page shows "Wrong firmware, inactive" and the camera is left untouched.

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
- **Now**: whether H+ is selected and the NEF bit depth the camera will use, for example `H+, RAW 12-bit (1/2)` or
  `not H+, RAW 14-bit (1/0)`. The numbers in brackets are the firmware's release-mode values (`1/2` = H+). An error text
  appears here if something is missing (for example "Wrong firmware, inactive").

The module keeps checking the release mode while Fenestra runs and changes the bit depth after you switch into or out of H+.
Before a burst, the **Now** row tells you which bit depth the camera will use.

The choice is remembered across power-off. Each change creates a small file `FENESTRA/zfbsNNNN.sel` (for example
`zfbs0003.sel`, text `zf-burst h=1`; 1 = on, 0 = off); at start the newest one is applied. Fenestra's card access can only
create files, so older ones stay; you may delete them on a computer (keep the newest).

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

The decision logic (which release-mode values count as H+, the bit depth asked for, the save file, the status text, and that
every text is drawable in all camera languages) has a host unit test that needs no camera or emulator:

```sh
cc -std=c11 -w -I src -I /path/to/Fenestra/include -o test_logic tests/test_logic.c && ./test_logic
```

## Test status

| Check | Result |
|---|---|
| Preflight words match the C 3.01 firmware (stock EG and two Fenestra link81 cores) | passed |
| `.wlm` package validation for `zf-c301`; the release `.wlm` is reproduced byte-for-byte by Fenestra's `build_sdk_module.py` | passed |
| Host unit test `tests/test_logic.c`: H+ detection, bit depth for H+ / CH / CL / S / C15 / C30 / unread values, option on / off, stopping; save file name and parser; status text; all texts drawable in every UI language and at most 27 characters | passed |
| zf-qemu on the link81 Fenestra firmware, H+ selected: after Fenestra activation the capture's bit-depth flag (`0x0A03CD91A8`) changed from 1 (14-bit) to 0 (12-bit) and stayed 0; without the module it stayed 1 | passed |
| zf-qemu, wrong firmware (one preflight value changed in a test build): the module stays inactive and the bit-depth flag stays 1 | passed |
| Nikon Zf C 3.01 with Fenestra (real camera): NEF in H+ at 14 fps, with a pre-release build of the same logic (without the preflight and the font fix) | passed |

Not measured: the H+ rate with the electronic shutter, and how long a 14 fps NEF burst lasts before the buffer fills (this
depends on the card).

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
