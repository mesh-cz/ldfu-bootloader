# LDFU bootloader

[![Ko-fi: Support the development](https://img.shields.io/badge/Ko--fi-Support%20the%20development-FF5E5B?logo=kofi&logoColor=white)](https://ko-fi.com/wamidev)

Source code of the LDFU bootloader for nRF52840 MeshCore repeaters: it receives
the firmware **over the radio** (GFSK on the SX1262) from an LDFU updater. USB
DFU (UF2 drive and serial, double reset) stays for recovery; there is no
Bluetooth DFU.

**What LDFU is, how it works, how to move from OTAFIX and which versions work
together:** see the repository **LDFU**. Updater firmware: repository
`ldfu-updater`. Web page: <https://tools.meshcore.cz/ldfu>.

Status: stable **1.1.0** (LDFU protocol version 2: the token never goes on the
air, START proves it with HMAC-SHA256, FINISH checks the SHA-256 of the image).

**Bootloader 1.1.0 needs LDFU updater 1.1.0 or newer.** Update the updater
first, then the bootloaders: updater 1.0.x does not list repeaters with 1.1.0.
Changes: [CHANGELOG.md](CHANGELOG.md).

## Boards

| Board | Board id | Files (`<board>`) |
| --- | --- | --- |
| Heltec T114 | 1 | `heltec_t114` |
| RAK4631 / WisMesh | 2 | `wiscore_rak4631_board` |
| XIAO nRF52840 + Wio-SX1262 | 3 | `xiao_nrf52840_ble` |
| XIAO nRF52840 Sense + Wio-SX1262 | 4 | `xiao_nrf52840_ble_sense` |
| ProMicro (Faketec) + E22-900M22S | 5 | `promicro_nrf52840` |
| YomaMesh (ProMicro + E22P-868M30S) | 6 | `yomamesh_e22p` |
| AlbaMesh nRF E22P (ProMicro + E22P-868M30S) | 7 | `albamesh_e22p` |
| Seeed SenseCAP Solar P1 | 8 | `sensecap_solar_p1` |

Radio wiring of each board is in `src/boards/<board>/ldfu_board.h`, taken from
the MeshCore variants.

**XIAO nRF52840:** many boards ship with the Sense bootloader. If
`INFO_UF2.TXT` on the UF2 drive says `Board-ID: nRF52840-SeeedXiaoSense-v1`,
use the `xiao_nrf52840_ble_sense` files.

**ProMicro, YomaMesh, AlbaMesh:** their stock (OTAFIX/Adafruit) bootloaders
all say `Board-ID: nRF52840-promicro`. Pick the files by the actual board:
the `promicro_nrf52840` bootloader drives an E22P amplifier with 22 dBm. The
LDFU bootloaders of YomaMesh and AlbaMesh say `nRF52840-YomaMesh-E22P` /
`nRF52840-AlbaMesh-E22P`.

## Release files

Every release has these files for each board:

| File | Use |
| --- | --- |
| `update-<board>_ldfu-<version>_nosd.uf2` | bootloader update from the UF2 drive (double reset); the firmware stays |
| `update-<board>_ldfu-<version>_radio.zip` | bootloader update over the radio with an LDFU updater (LDFU 1.0.1 or newer on the board; for 1.1.0 updater 1.1.0 or newer); the firmware stays |
| `<board>_ldfu-<version>_s140_<sd>.zip` | bootloader + SoftDevice for `adafruit-nrfutil` or a Bluetooth DFU app (OTAFIX erases the firmware when it installs it) |
| `<board>_ldfu-<version>_s140_<sd>.hex` | bootloader + SoftDevice for an SWD programmer |
| `size-report-<version>.md`, `SHA256SUMS.txt` | sizes, checksums |

## Build

```sh
git submodule update --init
make BOARD=heltec_t114 all            # LDFU bootloader for one board
tools/ldfu_size_report.sh             # all LDFU boards + size report
```

Requires the Arm GNU toolchain (releases use 12.3.Rel1) and `adafruit-nrfutil`.

## Code

- `src/ldfu/ldfu_transport.c`: the repeater side of the LDFU protocol version 2
  (`docs/PROTOCOL.md` in the repository LDFU; 1.0.x speaks version 1): beacons
  with a nonce, START proven with HMAC-SHA256 of the session token and carrying
  the SHA-256 of the image, windowed DATA, FINISH checks, resume, token record,
  request slots, bootloader update (START mode `0x02`).
- `src/ldfu/ldfu_sha256.c`: SHA-256 and HMAC-SHA256 (the LDFU updater uses the
  same file).
- `test/sim/`: the radio DFU code and the updater session run against each
  other on the host, with loss, outages, power cuts and an attacker on the air
  ([test/sim/README.md](test/sim/README.md)).
- `src/ldfu/ldfu_radio*.{c,h}`: SX1262 GFSK driver.
- `src/ldfu/ldfu_params.h`: the hand-over block from the firmware
  (`start ldfu ota`).

Implementation notes:

- The erase (about 11 s for 480 KB) and the CRC checks block the main loop.
  The LDFU time tick stops for them: it runs through the app_scheduler queue
  (30 events), which would overflow and reset the chip through
  `APP_ERROR_CHECK`.
- LDFU has no BLE DFU, so the OTAFIX `dfu_ble_svc.c` and with it the
  bootloader's `SVC_Handler` are gone. USB DFU calls
  `sd_softdevice_is_enabled()` before the MBR forwards interrupts to the
  SoftDevice, so the call ends in the bootloader; LDFU has its own small
  `SVC_Handler` in `src/main.c` for it.
- The DFU core writes through `flash_nrf5x_write()`, which caches one 4 KiB
  page and does not split a write that runs past it. A 240-byte chunk crosses
  a page boundary about every 17 chunks; the receiver hands such a chunk over
  in two parts.
- Memory: bootloader `0xF4000–0xFD800`, MBR parameter page `0xFE000`,
  settings page `0xFF000` (token record at `+0x800`, request slots at
  `+0xC00`), staging area for a bootloader update `0xE0000`.

## Versions

LDFU has its own numbering, kept in the file `LDFU_VERSION`:

- versions `x.y.z`, never a hyphen inside the version;
- release tag `ldfu-v<version>`, e.g. `ldfu-v1.0.1`;
- the label is `ldfu-<version>`: in `INFO_UF2.TXT`, the file names and what
  MeshCore firmware reads (`get bootloader.ver`; the `ldfu-` prefix marks an
  LDFU bootloader);
- a build of any other commit adds `+g<commit>`, uncommitted changes add
  `.dirty`, e.g. `ldfu-1.0.1+g5763662`;
- the numeric bootloader version (`BOOTLOADER_VERSION_REGISTER`, the beacon,
  the LDFU web page) is `x.y.z`. LDFU versions start above the
  OTAFIX/Adafruit 0.x versions that application cores compare against.

Every release (Releases) has the files of every board, built from the tagged
source, and `SHA256SUMS.txt`.

Changes in each version: [CHANGELOG.md](CHANGELOG.md).

## Support the development

If LDFU saved you a trip to a repeater and you want to support further development,
you can chip in on [Ko-fi](https://ko-fi.com/wamidev). Thank you!

## Credits

- [OTAFIX](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) by
  oltaco: the base of this bootloader (board support, USB/UF2 DFU, DFU core).
- [Adafruit nRF52 Bootloader](https://github.com/adafruit/Adafruit_nRF52_Bootloader)
  by Adafruit Industries, on which OTAFIX builds.
- The SX1262 driver in `src/ldfu/ldfu_radio*.{c,h}` is derived from the
  [GDFU bootloader](https://github.com/jbrazio/gdfu-bootloader),
  Copyright (c) 2026 Joao Brazio, MIT License.

License: MIT, see [LICENSE](LICENSE).
