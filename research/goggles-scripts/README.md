# goggles-scripts/: helper and analysis scripts from the analog and Wi-Fi sessions

| File | Runs on | What it does |
|---|---|---|
| `avana.py` | PC | Rebuilds one field from an `AVLIVE_DUMP` gain-update dump (same model as `avlive`) and scores it |
| `sw_lo.py` | PC → goggles | Sweeps the receive LO across the channel-filter slope, runs `avlive` on the goggles at each step, scores the video. Set `WO_ROOT` to the repo root if run from elsewhere |
| `slotana.py` | PC | Tests whether a buffer dump holds samples or demodulated bits (zero fraction, distinct values, autocorrelation per interpretation) |
| `wssh.sh` | PC | SSH to the goggles over their Wi-Fi address. Needs `GOGGLES_IP` and `SSH_ASKPASS` (a script that prints the root password) |
| `swap-driver.sh` | goggles | Hot-swaps the `88x2cu.ko` Wi-Fi module in `/record/usbwifi/mods/` and brings the usbwifi plugin back up; run detached, the link drops during the swap |
| `uart-logger.sh` | PC | Logs the goggles' UART console (`/dev/ttyUSB0`) across reboots; `UART_LOG` sets the file |
| `bc-shim.sh` | PC | Minimal `bc` replacement for the Realtek driver Makefile's version checks, for build hosts without `bc` |
