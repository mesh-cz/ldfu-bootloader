# Changelog

Versions of the LDFU bootloader (`LDFU_VERSION`, tags `ldfu-v<version>`).

## 1.0.1 (2026-12-18)

First stable release.

- Firmware update over the radio (SX1262 GFSK, LDFU protocol version 1):
  beacons, START with the session token, windowed DATA with resend bitmap,
  FINISH with CRC32 and the init packet CRC16, resume of an interrupted
  transfer, token record in flash that protects a half-written image.
- `start ldfu ota` from MeshCore Czech firmware: the request comes in RAM
  (`GPREGRET = 0xA8`) and, with firmware v1.19.0.03 and newer, also in flash,
  so it survives a restart that turns into a Cold Boot.
- Radio DFU also without a token when there is no valid firmware or with the
  DFU + FRESET buttons held at power-up; without a session it returns to a
  valid firmware after 10 minutes.
- Bootloader update over the radio (START mode `0x02`): the image goes to a
  staging area, is checked to be an LDFU bootloader for this board and is
  copied by the MBR at the next start. The firmware and its settings stay.
- USB DFU stays (double reset, UF2 drive and serial); no Bluetooth DFU.
- 8 boards: Heltec T114, RAK4631 / WisMesh, XIAO nRF52840 (and Sense),
  ProMicro, YomaMesh, AlbaMesh, SenseCAP Solar P1. YomaMesh and AlbaMesh
  report their own Board-ID; E22P boards drive the amplifier with 5 dBm.
- Known issues: on YomaMesh a restart sometimes turns into a Cold Boot and
  the update then does not start; on ProMicro the radio update does not work
  yet (use USB).
