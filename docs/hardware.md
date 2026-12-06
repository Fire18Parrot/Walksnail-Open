---
layout: page
title: Hardware
---

Physical access points, pinouts and board-level notes. This page is new and
will grow as more hardware gets opened up; right now it covers the VTX debug
UART.

## Walksnail 1S VTX V2 (Artosyn AR9201) — debug UART pads

![VTX debug UART pads, with the wiring to a USB-TTL adapter](images/vtx-uart-pinout.png)

Exposed pads on the VTX board carry a UART wired to **both U-Boot and the
Linux login console** (`ttyS0`) — a separate interface from the MSP/OSD UART
that `fpv_sky_service` uses on the FPV link (`ttyS1`).

Wiring, from the board side to a USB-TTL adapter:

| Wire color | Signal |
|---|---|
| Yellow | TX (board) |
| Blue | RX (board) |
| Red | GND |

115200 8N1 gets a normal boot log: ROM code → miniloader → SPL → U-Boot
(`U-Boot 2017.07Arto`) → Linux (`art_sirius login:`). Both the U-Boot console
and the Linux root login are password-protected; see
[uboot-password.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/uboot-password.md)
and [vtx-root.md](https://github.com/Fire18Parrot/Walksnail-Open/blob/main/analysis/vtx-root.md)
for what's been found out about each.

On the unit these pads were found on, the USB-C port is physically
non-functional (a pre-existing hardware fault, not something this project
caused), which is what made finding this console worthwhile in the first
place — see `vtx-root.md` for why that also rules out the USB-storage-based
recovery path on this specific unit.
