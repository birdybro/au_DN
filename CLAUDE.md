# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

`au_DN` reverse-engineers the **Audeze Maxwell**'s control protocol on Linux.
Audeze ships no Linux companion app; this repo replaces it. The output is
`audezectl`, a small C tool that talks to the Maxwell USB dongle over
`/dev/hidraw` using the Airoha **Race** protocol.

Hardware: Audeze Maxwell + 2.4 GHz USB dongle (`3329:4b19`). The dongle
exposes a vendor-defined HID interface (Usage Page `0xFF13`):

- HID Report ID `0x06` (output, 61 bytes) — host → dongle
- HID Report ID `0x07` (input, 61 bytes) — dongle → host

Each direction wraps Race packets with a 2-byte LE outer length: `[ReportID]
[len LE] [race bytes…]`. Race packet header is `[head] [type] [len LE]
[cmd_id LE]`, with `head=0x05` for normal commands and `type` ∈ {0x5A request,
0x5B response, 0x5C no-response notify, 0x5D indication}. One input report can
pack multiple Race packets back-to-back; honour the outer `len` field.

## Build / run / test

```sh
make                              # builds ./audezectl
./audezectl battery               # 2/4
./audezectl version               # agent-client-version=02
./audezectl role                  # aws-role=01 00
./audezectl raw <hex-race-bytes>  # send arbitrary Race packet, hex-dump reply
```

No deps beyond a C compiler and Linux hidraw. The udev rule in
`udev/70-audeze-maxwell.rules` grants the `audio` group access to the dongle.

## Layout

```
src/audezectl.c      CLI / command dispatch (entry point)
src/race.{c,h}       Race packet codec — pure, no I/O
src/transport.{c,h}  /dev/hidraw I/O + outer-wrapper framing + flush/poll
tools/probe.c        Throwaway scaffolding from the RE phase, kept for ad-hoc
                     opcode probing
udev/                System integration files
Audeze_Setup_1.1.29/ Extracted Windows installer payload, gitignored. Source
                     of truth for opcodes — DO NOT commit. The interesting
                     binaries are AirohaHidCoreLib.dll (HID protocol; PDB path
                     leaks `D:\All\0_Audeze\0_Maxwell\HIDSourceCode_V3.4.9`)
                     and AirohaPeqLibrary.dll (PEQ biquad coefficients).
```

## Reverse-engineering workflow

For protocol work, prior decompilation lives under `/tmp/au_dn_ghidra/` and
`/tmp/au_dn_decomp*.txt` (Ghidra headless dumps of the Windows DLL). When
adding a new command, the typical loop is:

1. Find the relevant `RaceXxx::RaceXxx` constructor in `decomp2.txt`; the line
   `*(undefined2 *)(param_1 + 0xb4) = 0xXXXX;` gives the Race CmdId.
2. Add the constant to `enum race_cmd_id` in `src/race.h`.
3. If the command takes a payload, read the `Set*` worker in `decomp.txt` to
   see what bytes go into the payload (often a struct laid out at
   `BaseApiScheduleData + 0x40`).
4. Add a sub-command in `audezectl.c`, then verify against the device. The
   `raw` subcommand is great for one-shot trials before committing to a typed
   API.

The Maxwell-specific UI surface (sidetone, ANC, EQ, game/chat mix, mic vol)
lives in scheduler IDs at `BaseApiScheduleData+0x38` (e.g. `0x09`=battery,
`0x32`=GetSidetoneLevel, `0x33`=SetSidetoneLevel) — these are NOT the wire-
level Race CmdIds; the scheduler maps them. To get the wire CmdId, follow the
worker function (e.g. `FUN_180007460` is the scheduler-submit, fan-out is by
the ID at offset 0x38).

For prior art: `auracast-research/race-toolkit` on GitHub speaks the same Race
protocol (Python; covers BLE/RFCOMM/USB-HID). The USB-HID outer-length wrapper
came from there — the Audeze DLL's `genRawRacePacket` only builds the inner
Race bytes; the wrapper is added one layer up. Cross-reference its
`librace/transport.py:USBHIDTransport.send()` if confused.

## Things to avoid

- Don't send packets containing CmdIds in the FOTA range (`0x1102`, `0x1103`,
  `0x1C00`–`0x1C1B`) or storage range (`0x0402`, `0x0404`) without the
  user's explicit OK. Wrong bytes there can brick the dongle or wipe its NV.
- Don't commit anything from `Audeze_Setup_1.1.29/` — it's their proprietary
  binary distribution.
