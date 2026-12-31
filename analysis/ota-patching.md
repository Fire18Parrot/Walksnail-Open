# Patching OTRA update files

Scope: what can be changed in an `Avatar_*.img` OTRA v4 container, what breaks
the vendor signature, and the tool that automates the safe parts.

## What the verifier checks

From `work/sky_extracted/initramfs/usr/lib/libar_flash.so` (39-era initramfs):

| Function | Address | Role |
|---|---:|---|
| `do_verify_image` | `0xd16d` | header checks: `OTRA`, `hash_size == 0x20`, `sig_size == 0x100`; then RSA |
| `rsa_verify_image` | `0x8ce5` | `pow(sig, e, n)` vs `sha256(image[0x160:])` |
| `do_upgrade_version` | `0xd4d1` | version/dependency gate |
| `do_upgrade` | `0xdf35` | writes partitions using the `upgrade` flags |

The hash is over **`image[0x160:]`**. The first 0x160 bytes are not covered:

```
0x000  fixed header (magic, sizes, counts, object_version, depend_version, ...)
0x040  sha256(payload)                    32 bytes
0x060  RSA signature                     256 bytes
0x160  -- start of signed payload --
       rom, loader, env, partition table, segment table, segment data
```

Consequences:

- **`object_version` (0x2a) and `depend_version` (0x2e) can be changed without
  invalidating the signature.** They sit before 0x160.
- The **partition table is inside the signed payload** (it starts at
  `metadata_end` values around 0x9062c, after 0x160, and is covered by the
  hash). Changing a partition's `upgrade` flag therefore invalidates the RSA
  signature, exactly like changing a payload.
- **Correction (2026-12-20, confirmed under emulation and then on a V1):** an all-zero signature
  is *accepted* by the stock `rsa_verify_image`. It compares only
  `mp_unsigned_bin_size(sig^e mod n)` bytes, which is 0 for `sig = 0`. A
  repacked image with a correct SHA-256 at 0x40, a zero signature and
  `img_size = file length - 0x160` passes. See `v1-backport-39.44.27.md` §3.

## What `tools/ota_patch.py` does

```sh
# show the header, partitions, flags, hash and (optionally) signature
tools/ota_patch.py info Avatar_Gnd_39.44.18.img --key stock.pem

# change only the unsigned version fields; signature stays valid
tools/ota_patch.py patch in.img out.img \
  --object-version 0xffffffff --depend-version 0 \
  --key stock.pem

# force every partition to upgrade: signed edit, needs --allow-unsigned
tools/ota_patch.py patch in.img out.img --force-upgrade \
  --zero-signature --allow-unsigned
```

`--force-upgrade`, `--upgrade NAME=0|1`, `--zero-signature` and
`--recompute-hash` are refused without `--allow-unsigned`, because the vendor
signature cannot be regenerated.

Verified on `Avatar_Gnd_39.44.18.img`:

- version-only patch → `sha256(payload)` unchanged, signature **OK** with the
  stock key;
- `--force-upgrade` → payload hash changes, signature **MISMATCH** (expected).

## Version fields: what is known and what is inferred

`do_upgrade_version` calls a callback from the upgrade context and then the
helper at `0xd0dc`; strings include `current higher version: %u`,
`depend version: %u` and `dep_version: 0x%x`. **[I]** `object_version` is the
image's version used for the downgrade decision, and `depend_version` is the
minimum current version accepted. Setting `object_version` high and
`depend_version` to 0 should be permissive, but the exact comparison has not
been exercised on hardware. Treat it as an experiment; keep a stock OTA and the
recovery image available.

## Installing an image whose signature is broken

The only options are:

1. **Raw partition write** (U-Boot `qspi write`, or Linux `flash_erase` + `dd`).
   The OTRA verifier is not involved. This is how the project already stages
   `userapp` and the patched kernel.
2. **Bypass the verifier**: patch `rsa_verify_image` to return 0 in the
   initramfs `libar_flash.so`, or patch U-Boot's `do_upgrade`. This has not
   been implemented here; it requires rebuilding the kernel initramfs (or the
   U-Boot image) and disables validation for every future update.

The stock RSA key is
`work/sky_extracted/initramfs/etc/artosyn_upgrade_public_rsa2048.pem`
(2048-bit, `e = 65537`, no PKCS#1 padding). Losing the private key is why a
modified payload cannot be re-signed; use the all-zero signature described above instead.
