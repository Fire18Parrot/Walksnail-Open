# Password cracking campaign

> **Archived.** Cracking is no longer needed: USB root works without the password, and the patched
> kernel and U-Boot have known ones.

Host: single NVIDIA RTX 2060 (hashcat 8.1, `-O -w 3`). Measured: raw MD5
~17–30 GH/s; md5crypt (mode 500) ~82 MH/s.

## Targets

| Target | Type | Value | Relevance |
|---|---|---|---|
| Root (newer 39.44.18 / Sky, = 23.23.4) | md5crypt | `$1$ShTcuFXK$uvha4kRPm.fu7REVAQLNt1` | root shell on 39.44.18 and 23.23.4 |
| U-Boot token (newer) | raw MD5 | `83c8629b28f36b88e970c2952c174949` | console authorization on 39.44.18 |
| U-Boot token (old 20/23) | raw MD5 | `a2a0d0eb…` (constant present in old U-Boot) | 23.x/20.x console |
| Root (alpha 20.22.4) | md5crypt | `$1$GwSWKfha$iuZRv1S/PQxIoIPNgFT68/` | **solved: `artosyn`** |

The newer-firmware root hash is identical to the 23.23.4 one, so one crack
covers both. The V1 Gnd 39.44.18 OTA omits the kernel, so the hash is taken from
the 39.44.18 Sky kernel (the only 39.44.18 kernel available).

## Completed (no hit)

Root hash, CPU + GPU:
- rockyou (14.3M) plain, firmware dictionary (449k), digits 1–7 (11.1M) — CPU.
- rockyou + best66; rockyou + d3ad0ne — GPU.

U-Boot token (`83c8629b…`), GPU (`crack.sh`):
- `[a-z0-9]^8`, `[a-zA-Z0-9]^7`, `[a-z0-9]^7`, `?a^6`, `?a^7`
- firmware dict + best66/dive; rockyou + best66/dive/toggles; rockyou hybrids.

## Running / queued

- `crackroot.sh` — finishing `rockyou+d3ad0ne`, then firmware dict,
  `[a-z0-9]^6`, `[a-z0-9]^7`, `?a^6`.
- `chain2.sh` waits, then `crackroot2.sh` (fwdict/rockyou with T0XlC, dive,
  leetspeak, rockyou-30000; `[a-z0-9]^6/^7`, `[a-z]^7/^8`), then `crack2.sh`
  for the newer U-Boot token (`[a-zA-Z0-9]^8`, heavier rules) if unfound.

## Notes

- The U-Boot token is validated as raw MD5 of the first command token; every
  generic space up to 7 printable chars is exhausted, so it is likely a longer
  vendor secret.
- The root hash is md5crypt and still open; the deeper rule/mask phase is the
  remaining hope. If it fails, the alpha route (root/`artosyn`) is the practical
  way to obtain a shell.
