<p align="right"><b>English</b> | <a href="h-plus-raw.zh-CN.md">简体中文</a></p>

# Nikon Zf C 3.01: why NEF in H+ is 11 fps, and what zf-burst changes

Notes behind zf-burst (module id `zf-burst`). Addresses are EXPEED virtual addresses in the C 3.01 EG image (load base
`0x40160000`). They were found by static disassembly and checked with memory reads in the zf-qemu emulator. The stock EG and
the Fenestra link81 cores are identical at every address below.

## Stock rates

Nikon's Zf manual gives continuous H (extended), H+, as 14 fps for JPEG/HEIF and 11 fps for NEF (RAW) and NEF + JPEG/HEIF
with the mechanical or electronic front-curtain shutter. With the electronic shutter (silent mode) it gives 15 fps for JPEG
and 8.3 fps for NEF.

## A dead end: the CH / CH* interval table

The firmware has a table of frame intervals in milliseconds in writable `.data` at `0x0A02B71FD0`: 3 rows (shutter type) ×
{CH, CH extended} × {12-bit, 14-bit}, `u32`. The CH-extended entries are `{71, 89}`, `{71, 89}`, `{66, 120}`: 71 ms = 14 fps
and 89 ms = 11.2 fps, exactly the JPEG and NEF rates.

It is read by `0x40F07EE0` / `0x40F07FE0` (column = the capture bit-depth flag, row = derived key `0x1FE6`). An early version
of this module rewrote the 14-bit entries to 71 ms. In zf-qemu the table changed as intended, **but on a real camera NEF in H+
stayed at 11 fps.** The table is not what limits the rate. Its readers only:

- copy `1,000,000 / ms` into the shot record (capture set-up, `0x40F53D94` → `+0x390`, copied to `+0x1BB4` at `0x40F54114`),
  next to other metadata;
- feed status values (`0x40FA0A38` → `0x0A03CD91C4`…`0x0A03CD91CC`, then UI properties `0x17AB` / `0x17AF`).

The limit is the 14-bit capture itself: with the bit depth set to 12 bit (below), NEF in H+ runs at 14 fps on a real camera
with the stock table. The 14-bit sensor readout takes longer, and the camera's capture sequence waits for it.

## The bit-depth setting

- `eDSID_Setting_RawAdBits`, Data Store ID `0x0600040A`, default `1` = 14-bit, `0` = 12-bit. The Zf has no menu item for it,
  so stock NEF is always 14-bit.
- The capture uses a derived copy: key `0x1F16` (built in `0x40E9A28C`), cached by the status task at `0x0A03CD91A8`
  (handler `0x40FA2F78`). That cached value is the column the interval lookup reads, so it shows which depth the next capture
  uses.
- In zf-qemu, setting `0x0600040A` to `0` from the module's task changes `0x0A03CD91A8` from 1 to 0 within the first
  observation (< 10 s), and it stays there.

Settings access (as in Fenestra's photo-tools module), called through Fenestra native function bindings:

| Function | Address | Code at the address |
|---|---|---|
| `uint32_t prop_get(uint32_t id)` | `0x403F6118` | `b 0x410A1D54` |
| `uint32_t prop_set(uint32_t id, uint32_t value)` | `0x403F611C` | `b 0x410A205C` |

## Release mode

The status task (`0x40FA09D8`…`0x40FA0A38`) keeps the inputs of the interval lookup in RAM:

| Word | Source | Values |
|---|---|---|
| `0x0A03CD9188` | derived key `0x2000`, written at `0x40FA2B08` (code `0x40FA2AF8: mov x8,#0x9188; movk x8,#0x3cd,lsl 16`) | `1` = continuous |
| `0x0A03CD9194` | derived key `0x1F26`, written at `0x40FA3110` (code `0x40FA30EC: mov x21,#0x9194; ldr w8,[x19]`) | `0` = CL, `1` = CH, `2` = CH extended (H+) |
| `0x0A03CD91A8` | derived key `0x1F16` | capture bit depth, `1` = 14-bit, `0` = 12-bit |

The interval lookup treats `1 / 2` as CH extended (`0x40F07EE0`: `w0 == 1 && w1 == 2`). C15 and C30 have other values in the
second word.

## The module

1. Opens `core.machine` and checks six instruction words (preflight; 4-byte reads, because `core.machine` only accepts
   naturally aligned reads):

   | Address | Expected `u32` | Code |
   |---|---|---|
   | `0x403F6118` | `0x1432af0f` | `b 0x410A1D54` |
   | `0x403F611C` | `0x1432afd0` | `b 0x410A205C` |
   | `0x40FA2AF8` | `0xd2923108` | `mov x8,#0x9188` |
   | `0x40FA2AFC` | `0xf2a079a8` | `movk x8,#0x3cd,lsl 16` |
   | `0x40FA30EC` | `0xd2923295` | `mov x21,#0x9194` |
   | `0x40FA30F0` | `0xb9400268` | `ldr w8,[x19]` |

   Any difference: status "Wrong firmware, inactive", nothing is declared, read or set.
2. Declares `prop_get` / `prop_set` as native bindings (`zf.burst.dsget`, `zf.burst.dsset`), opens `card.files`, applies the
   newest `zfbsNNNN.sel`, builds the page.
3. While idle, every few calls: reads the two release-mode words (`FX_MACHINE_READ`, 8 bytes at `0x0A03CD9188` and
   `0x0A03CD9190`), reads `0x0600040A`, and if it differs from the wanted value (`0` in H+ with the option on, else `1`) calls
   `prop_set` and reads it back. The status row is redrawn only when something it shows changed.
4. On STOP: `prop_set(0x0600040A, 1)`.

Resources: Fenestra services `core.machine` and `card.files` (optional: without it the choice is not remembered), two native
function bindings, no hooks, no code pages, no memory allocation, default stacks.
