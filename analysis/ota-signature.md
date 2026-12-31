# OTRA image signature scheme

The full-OTA updater (`artosyn_upgrade`, `libar_flash.do_verify_image`, and
U-Boot's `do_upgrade`) verifies an OTRA image as follows:

- Header: magic `OTRA`, `hash_size == 0x20`, `sig_size == 0x100`.
- `sha256 = SHA-256(image[0x160:end])`.
- Signature = 256 bytes at `0x60`.
- Verification: `pow(signature, e, n) % n` must equal `sha256` left-padded to
  256 bytes. **Raw RSA only — no PKCS#1 padding.** (`e = 65537`.)

Consequence: `openssl dgst -verify` / `-verifyrecover` (PKCS#1 v1.5) always fail
on these images even though the signature is valid. The stock public key is
`work/sky_extracted/initramfs/etc/artosyn_upgrade_public_rsa2048.pem`
(DER SubjectPublicKeyInfo, 2048-bit).

Verifier: `tools/otra_verify.py <image.img> [key.pem]`.

Verified with the stock key:

| Image | Signature |
|---|---|
| `Avatar_Gnd_20.22.4.img` (alpha) | OK |
| `Avatar_Gnd_23.23.4.img` | OK |
| `Avatar_Gnd_39.44.18.img` (V1) | OK |

All three use the same key. A user-supplied *stock* OTA therefore passes the
official USB recovery; images signed with another key are rejected.

**Exception (2026-12-20):** the vendor updater also accepts an **all-zero** signature when
the SHA-256 is right. Confirmed on a rooted V1 through the SD update; see
[`v1-backport-39.44.27.md`](v1-backport-39.44.27.md) §3.

## Avatar Goggles X uses the same signing key (confirmed, 2026-12-12)

The newer **Avatar Goggles X** (`AvatarX_Gnd_*.img`, also OTRA, same AR9201
"Sirius" SoC and the same 39.x partition layout as V1) is signed with the
**same RSA-2048 key** as the V1 goggles.

No stock public-key tree was available this session, so the modulus was
recovered directly from two signatures (same `e = 65537`, raw RSA):

```
n = gcd(s_V1^e - H_V1, s_X^e - H_X)   # small cofactors stripped
```

Recovered modulus (cross-check against
`.../etc/artosyn_upgrade_public_rsa2048.pem` when a tree is extracted):

| Field | Value |
|---|---|
| bits | 2048 |
| SHA-256 of the 256-byte big-endian modulus | `67afaf114f7a8fa5809cd7c432d6acdd10a478a02326597e1e60d0db08c61247` |
| head 16 | `b33f235a606c234425bf54deb850895c` |
| tail 16 | `6f72077be32ac823f53629f1573c2279` |

Images that verify under the recovered `n` (`pow(sig, e, n) == H`):

| Image | Model | Verify |
|---|---|---|
| `Avatar_Gnd_39.44.18.img` | V1 | OK |
| `Avatar_Gnd_20.22.4.img` (alpha) | V1 | OK |
| `AvatarX_Gnd_39.44.18.img` | Goggles X | OK |
| `AvatarX_Gnd_39.44.4.img` | Goggles X | OK |

Reproduce: `tools/otra_verify.py <img> <key.pem>` once a stock PEM is
extracted, or re-run the two-signature gcd (needs GMP/`gmpy2`; here via
`nix-shell -p 'python3.withPackages(ps:[ps.gmpy2])'`).

### Consequence for rooting Goggles X (inferred)

- **Confirmed:** X's stock SD/USB OTA verifier accepts any image signed by
  this key — including the V1 **alpha `20.22.4`** (verifies under the same
  key, per the table above). No X-native alpha exists (the hardware postdates
  `20.22.4`), so the V1-signed alpha is the only pre-signed, root-granting
  image X will accept, and is the candidate write channel.
- **Confirmed (alpha structure, from `tools/ota_patch.py info`):** the alpha is
  the 12-partition layout (single `dtb`, single `userapp` `0x1d20000`). Its
  upgrade set is `logo/env0/optee0/uboot0/kernel/dtb/userapp/a7_rtos` — so it
  writes the alpha U-Boot (`kernel upgrade=1`, carries the known-root kernel;
  plaintext `welcome2anddy` present in the image) but does **not** write
  `spl0/spl1`/romcode. X-native SPL/DRAM bring-up is therefore preserved, and
  the alpha uses less flash than the 39 layout (updater rewrites the GPT).
- **Inferred, unverified on hardware:** whether the alpha's U-Boot / dtb /
  OP-TEE / kernel (built for V1) bring up an X board's peripherals. Same SoC
  and flash map make it plausible, but boot-compat is the residual risk. Do
  not flash without UART and a proven USB `u`-key recovery
  (`flash/recovery.md` Path A).

## Editing update files

The signature covers `image[0x160:]`. The 0x160-byte fixed header (including
`object_version` and `depend_version`) is outside it, but the partition and
segment tables are inside. See `analysis/ota-patching.md` and
`tools/ota_patch.py` for what can be changed while keeping the vendor
signature, and what requires a raw write or a patched verifier.
