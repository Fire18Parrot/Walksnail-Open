Walksnail-Open :: Goggles X port (gxos-x)
=========================================

What it adds to a rooted Avatar HD Goggles X (firmware 39.44.18):
  * an on-screen menu: hold UP (long press) about 45 s after boot
  * the Walksnail-Open plugin runtime (pluginctl + supervisor) with the hello example
  * the keyshim: while the menu is open the stock UI does not see the keys

It changes one line of /local/shell/run.sh (backup: run.sh.gxos.bak) and puts
everything else in /local/gxos (~140 KB). Nothing is flashed.

Install (root shell on the goggles; Mac/PC on the goggles' Wi-Fi):
  cat gxos-x.tar.gz | ssh root@192.168.42.1 'cat > /tmp/gxos-x.tar.gz'
  ssh root@192.168.42.1 'cd /tmp && gzip -dc gxos-x.tar.gz | tar xf - && sh gxos-x/install.sh'
  -> reboot the goggles

  (or copy the unpacked gxos-x folder to the SD card and run: sh /record/gxos-x/install.sh)

Menu keys: UP/DOWN move, MIDDLE select, BACK return, hold UP close.
Settings:  /local/gxos/menu.conf   GXMENU_STYLE=teal|dark|hud  GXMENU_TRIGGER=up-long|down-long|middle-long|record|back-long
Disable without uninstalling (next boot):
  rm /local/gxos/menu.enabled       menu
  rm /local/gxos/runtime.enabled    plugins
  rm /local/gxos/keyshim.enabled    keyshim (also disables the menu)
Each part also turns itself off if the stock UI dies after it starts on two boots in a row.
Boot log: /tmp/gxos-boot.log

Uninstall: sh gxos-x/uninstall.sh  (then reboot)

WARNING: do not use a long UP press on the stock UI without the menu running:
on the Goggles X it opens a hidden factory IR-sensor calibration page, and
pressing MIDDLE there overwrites /factory/fact_calib.json.
