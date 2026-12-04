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
official USB recovery; only images re-signed without the vendor key would be
rejected.

## Editing update files

The signature covers `image[0x160:]`. The 0x160-byte fixed header (including
`object_version` and `depend_version`) is outside it, but the partition and
segment tables are inside. See `analysis/ota-patching.md` and
`tools/ota_patch.py` for what can be changed while keeping the vendor
signature, and what requires a raw write or a patched verifier.
