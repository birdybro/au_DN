# au_DN — Audeze Maxwell control plane for Linux

`audezectl` is a small C tool that talks to the Audeze Maxwell's USB dongle
over `/dev/hidraw` using the Airoha Race protocol, so you can read battery
state and (eventually) drive sidetone, ANC, EQ, and game/chat mix from Linux.

Audeze ships no Linux companion app. This is a clean-room reimplementation
based on static analysis of their Windows software, cross-checked against the
publicly documented Race protocol.

## Status

Early. Working: `battery`, `version`, `role`, `raw <hex>`. The Maxwell-specific
opcodes for sidetone/ANC/EQ/etc. still need to be harvested from the Windows
binary (the Race CmdId table for the generic Airoha SDK is in `docs/`, but the
Audeze-specific ones live deeper).

## Build

```sh
make
```

No external dependencies — talks to `/dev/hidraw` directly via Linux ioctls.

## Install (optional)

```sh
sudo make install PREFIX=/usr/local
```

This drops `audezectl` into `$PREFIX/bin` and the udev rule into
`/etc/udev/rules.d/`. Without the udev rule the binary needs root or your
user must already have group access to the dongle's hidraw node.

## Usage

```sh
audezectl battery        # 2/4
audezectl version        # agent-client-version=02
audezectl role           # aws-role=01 00
audezectl raw 055A0200D60C   # send arbitrary Race packet, dump every reply
```

`raw` takes the raw Race packet bytes (head + type + length + cmd_id +
payload). The CLI wraps them in the USB-HID transport framing for you.

## Layout

```
src/         C sources (race codec, hidraw transport, CLI)
tools/       Throwaway scaffolding from RE work (probe.c)
udev/        70-audeze-maxwell.rules — grants `audio` group access to the dongle
```

## Hardware

Audeze Maxwell + 2.4 GHz USB dongle (USB ID `3329:4b19`). The dongle exposes a
vendor-defined HID interface (Usage Page `0xFF13`, Report ID `0x06` out / `0x07`
in) that wraps Airoha Race packets in a `[ReportID][len LE][race bytes]`
envelope. See `docs/protocol.md` once it lands for the full byte-level spec.

## License

MIT. See `LICENSE`.
