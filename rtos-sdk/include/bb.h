/* AR9201 baseband register block (2 KiB, mirrored at +0x800). Names: analysis/ (md notes). */
#pragma once
#define BB_BASE        0x60680000u
#define BB(off)        (BB_BASE + (off))
#define BB_CTRL        BB(0x000)   /* bits 0,1,22 resets; 2,23 scan-step start; 27,31 */
#define BB_TXCP(u)     BB(0x004 + 4 * (u))   /* [7:6] TX cyclic prefix per user */
#define BB_RXCP        BB(0x234)   /* [15:14] RX CP */
#define BB_AGC0        BB(0x408)   /* AGC/level words 0x408-0x410 */
#define BB_GAIN_A      BB(0x450)   /* per-chain gain status (AR8030 0xe30/0xe34 analogue) */
#define BB_GAIN_B      BB(0x454)
#define BB_SWEEP_E     BB(0x528)   /* sweep energy result, read by freq_sweep_isr */
#define SPI_RF_BASE    0x60681000u /* DesignWare SSI 3.22a to the RF8003S chips */
#define PKTBUF_TX      0x60644000u
#define PKTBUF_RX      0x60648000u
