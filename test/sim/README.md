# LDFU simulator

The radio DFU code of this bootloader and the session code of the LDFU updater,
built for the host and run against each other in virtual time. A full update
takes well under a second of real time, so every change can be checked against
loss, outages and power cuts before it goes to a repeater on the bench.

```sh
make -C test/sim run            # all scenarios, in both builds
make -C test/sim run S=resume   # scenarios whose name contains "resume", with their log
```

Two programs run the same scenarios with the same updater code:
`ldfu_sim` against this bootloader (protocol v2) and `ldfu_sim_v1` against the
transport of the released bootloader 1.0.1 (protocol v1, frozen copy in `v1/`),
because the updater must keep working with repeaters that still have 1.0.1.

It needs only a host `gcc`/`g++` and `make`.

## What is real and what is simulated

Real code, unchanged:

- repeater: `src/ldfu/ldfu_transport.c` (or `v1/ldfu_transport_1_0_1.c`),
  `src/ldfu/ldfu_sha256.c`, the SDK11 DFU core
  (`dfu_single_bank.c`), the init packet check (`src/dfu_init.c`), the flash
  page cache (`src/flash_nrf5x.c`), CRC16;
- updater: `session.cpp` and `scan.cpp` of `ldfu-updater`, as copies in
  `updater/`; its `ldfu_sha256.c` is the bootloader's file (checked equal).

Simulated (`stub/`, `world.cpp`, `upd_env.cpp`):

- **flash**: 1 MiB NOR flash (a write only clears bits), page erase 85 ms, word
  write 41 µs, both blocking the repeater as on the chip;
- **RAM** at `0x20000000`: the hand-over block of `start ldfu ota` survives a
  reset, not a power cut;
- **air**: 50 kbit/s airtime per frame, half duplex on both sides, the SX1262
  receive buffer holds the newest frame only, frequencies must match;
  per-frame loss each way, outages, frames dropped on purpose;
- **someone else on the air**: sees every frame and may change what arrives
  (`world::set_tamper`), or sends frames of its own;
- **power**: cuts at a time or in the middle of a chosen page erase or word
  write (the page is left half erased, the word half written);
- **the MBR**: `COPY_BL` copies the staged bootloader and restarts;
- **start-up**: the parts of `main.c` and `bootloader.c` that enter radio DFU
  and act on its end, as small copies in `bl_unit.c`.

Not simulated: the SX1262 driver (`ldfu_radio.c`), the CPU time of the hash
checks, USB/UF2 DFU, the watchdog. The hardware RNG gives numbers from the
seeded world random generator.

## Scenarios

| Name | What it checks |
| --- | --- |
| `normal` | 300 KB application, clean link, every chunk sent once |
| `loss10`, `loss30` | 10 % and 30 % frame loss each way |
| `outage-short` | 30 s without a link inside the session timeout |
| `outage-resume` | the updater gives up, the repeater suspends, a second session resumes and sends only what is missing |
| `bad-token` | a wrong token changes nothing; the right one works afterwards |
| `no-app-no-token` | blank repeater: radio DFU without a token |
| `power-cut-erase` | power cut during the erase: the token record brings back radio DFU with the token and the frequency |
| `power-cut-write` | the same in the middle of the transfer |
| `request-power-on` | `start ldfu ota` followed by a power-on reset: the request in flash is enough |
| `request-slots-full` | all 32 request slots taken: the page is compacted, the settings survive |
| `idle-timeout` | nobody comes: back to the application after 10 minutes |
| `finish-ack-lost` | the answer to FINISH is lost: the updater concludes from the silence |
| `bad-crc32` (v1 only), `bad-crc16` | a wrong image CRC is refused, nothing invalid starts |
| `cancel` | the user cancels: ABORT, then a new session works |
| `bl-update` | bootloader update: staged, copied by the MBR, staging area erased, application kept |
| `bl-wrong-board` | a bootloader of another board is refused |
| `bl-power-cut` | power cut while a bootloader is staged: the application still starts |
| `start-ack-lost` | the BUSY_ERASE answer is lost: the updater keeps asking past the erase, the repeated START keeps the session (no second erase) |
| `forged-chunk` | a chunk changed on the air so that CRC32 and CRC16 still match: v2 refuses the image (SHA-256), v1 accepts it (its known weakness) |
| `replay-start` | a START recorded from the air, replayed after a power cut (same token): v2 BAD_TOKEN and nothing erased, v1 erases (its known weakness) |
| `stale-nonce` (v2) | the updater missed the latest beacon: BAD_TOKEN with the new nonce, the second START works |
| `old-updater` (v2) | a v1 START (token in clear) gets BAD_PARAM, nothing changes |
| `sha256-vectors` | SHA-256 (FIPS 180-2 examples) and HMAC-SHA256 (RFC 4231) |

The checks look at the repeater flash (image in place, application valid,
token record gone), not only at what the updater reports.

The simulator finds the earlier bugs again: the chunk not split at the 4 KiB
page boundary (BAD_CRC on the bench), the bootloader size read after
`session_end()` (an early test build copied 0 bytes), a token record written after the
erase. For v2 it fails when the nonce does not change, the SHA-256 or the MAC
is not checked, or the updater gives up START after 5 s (a bug of updater
1.0.0 and an early 1.1.0 test build it found: a lost BUSY_ERASE answer ended the session while
the repeater had already erased the application).

## Updater code

`updater/` is a copy of `ldfu-updater/updater/src` (`session.cpp`,
`scan.cpp` and the headers they include). After a change there:

```sh
test/sim/sync_updater.sh [path to ldfu-updater/updater/src]
test/sim/sync_updater.sh --check [path]    # only compare
```

## Notes for changes

- A new static variable in one of the included repeater files must also be
  reset in `bl_reset_statics()` (`bl_unit.c`), or it survives a simulated
  reset.
- The flash is mapped at `0x30000000` (address 0 cannot be mapped on a host),
  RAM at `0x20000000`; `stub/dfu_types.h` moves the bootloader addresses
  accordingly. On 64-bit Linux the binary is linked with `-no-pie` so static
  data stays below 4 GiB (the code casts pointers to `uint32_t`).
