# LodePNG OSD-font decoder fuzzer

`GlassesUI` runs as root and loads **custom OSD fonts from the SD card**
(`/record/userfont`, selected via `font_update.ini`). Those fonts are **PNG**
glyph sheets, decoded by **LodePNG** embedded in `libmultimedia.so`
(`lodepng_decode`, `lodepng_decode_file`, `comp_osd_open`, `fbg_textFont`).
The embedded build reports `LODEPNG_VERSION_STRING "20180611"`.

This is the softest cable-free, no-teardown RCE candidate on the goggles: an
attacker PNG on the SD card is fully decoded in a root process by a single
old self-contained C decoder — far smaller and less hardened than the
libavformat `mov` demuxer (which resisted tens of millions of runs).

- `build.sh` fetches the exact LodePNG 20180611 source (commit 9426bf4) into
  `src/` and builds `lodepng_decode_fuzzer` (ASan+UBSan+libFuzzer).
- `lodepng_decode_fuzzer.cc` mirrors the device decode path: `lodepng_decode32`,
  `lodepng_decode24`, and a stateful decode with text/unknown-chunk reading.
- Seed `corpus/` with PNGs of varied colour types (gray/rgb/palette/rgba/16-bit)
  and run with `-max_total_time=<s>`; crashes land as `png-crash-*`.

Status: see `analysis/exploit-surface.md` section 8.
