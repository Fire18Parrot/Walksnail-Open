# Firmware partition inventory

Generated from the original OTRA images; hashes are SHA-256 of decompressed partition payloads.

## v1: `extracted/Firmware_固件/Avatar_Gnd_39.44.18.img`

- Container SHA-256: `cf503213e3aa6d66ba22dd84fb69269518def3e6d4da8c76f98d279a5c3a1723`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x10000 | 0x200000 | 0 | missing | `missing` |
| logo | 0x210000 | 0x380000 | 0 | missing | `missing` |
| env0 | 0x590000 | 0x10000 | 1 | 27777 | `8c3cf78b72520b387414a52f722252be0da8329cca671fa3f1e5900d226a052a` |
| env1 | 0x5a0000 | 0x10000 | 0 | missing | `missing` |
| optee0 | 0x5b0000 | 0x40000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x5f0000 | 0x40000 | 0 | missing | `missing` |
| uboot0 | 0x630000 | 0x80000 | 1 | 498048 | `233560f9234bd45dbb8bc63e1393a6b26a5283a7bd087297333807e43593e643` |
| uboot1 | 0x6b0000 | 0x80000 | 0 | missing | `missing` |
| kernel | 0x730000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0xf30000 | 0x10000 | 1 | 19328 | `f469716d6f9df3d30058b4b5744436968fa71b3563698133e96bae63ec4ed7dc` |
| dtb1 | 0xf40000 | 0x10000 | 0 | missing | `missing` |
| userapp0 | 0xf50000 | 0xd00000 | 1 | 10216484 | `43ef038c7c5ab29173cb2dad6ff5542171c072a7331ddfa7c67ab211a299a0d1` |
| userapp1 | 0x1c50000 | 0xd00000 | 0 | missing | `missing` |
| uiapp | 0x2950000 | 0xf00000 | 1 | 15146680 | `a513bdbff80c019f6184ebcfbbfbf0f62b6b7ab5f230e7a1464bdba549dffeb7` |
| a7_rtos | 0x3850000 | 0x600000 | 1 | 4775052 | `3f3f9b716d334a39bac638714d433ab809e4a52b5279b4afb0fe3a06daff4bad` |

## x: `extracted/Firmware_固件/AvatarX_Gnd_39.44.18.img`

- Container SHA-256: `0d0c106171ee2048e07d760c15800591c02f8297103a0963d7e79507d67a5a39`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x10000 | 0x200000 | 0 | missing | `missing` |
| logo | 0x210000 | 0x380000 | 0 | missing | `missing` |
| env0 | 0x590000 | 0x10000 | 1 | 28037 | `48ca7b1c10463ce63b63bec747df498e05a7b687994c53e2fa6ffc1e2d36ed20` |
| env1 | 0x5a0000 | 0x10000 | 0 | missing | `missing` |
| optee0 | 0x5b0000 | 0x40000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x5f0000 | 0x40000 | 0 | missing | `missing` |
| uboot0 | 0x630000 | 0x80000 | 1 | 490208 | `47a369702b77e6180c90ccc0bc0605f864a62d34ee344accca0652f405970353` |
| uboot1 | 0x6b0000 | 0x80000 | 0 | missing | `missing` |
| kernel | 0x730000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0xf30000 | 0x10000 | 1 | 19248 | `d8088a1d3d6e21fc3ab4ffa3296ccaa02e058a21f6f7455a5570f2346a3ef4af` |
| dtb1 | 0xf40000 | 0x10000 | 0 | missing | `missing` |
| userapp0 | 0xf50000 | 0xd00000 | 1 | 11123140 | `c54952a40478ca8a2ed80209589e1c2168e4a40011113a919a6045fa596c23cc` |
| userapp1 | 0x1c50000 | 0xd00000 | 0 | missing | `missing` |
| uiapp | 0x2950000 | 0xf00000 | 1 | 13691580 | `37acf5d061289c136ececd3b80297981242631464791700d2fee98a13f958a56` |
| a7_rtos | 0x3850000 | 0x600000 | 1 | 4774732 | `9af4f3c94ed345744f65c7e08a09641035da6f045100465f9dc670ed0c929b84` |

## lite: `extracted/Firmware_固件/AvatarLite_Gnd_39.44.18.img`

- Container SHA-256: `8e63ba6215d96f196bce245f7d67e537533a315f3be3dd8f5429f5b0acccb330`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x10000 | 0x200000 | 0 | missing | `missing` |
| logo | 0x210000 | 0x380000 | 0 | missing | `missing` |
| env0 | 0x590000 | 0x10000 | 1 | 27939 | `1748f4c0ffc85110fad3263d57fefd9800bfbc2442edf16966f53c73bff2741f` |
| env1 | 0x5a0000 | 0x10000 | 0 | missing | `missing` |
| optee0 | 0x5b0000 | 0x40000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x5f0000 | 0x40000 | 0 | missing | `missing` |
| uboot0 | 0x630000 | 0x80000 | 1 | 503904 | `bd7a70ffce1e4c5e5d3bba4914c6ecaf49e0d6ff50e423f78566074474deba90` |
| uboot1 | 0x6b0000 | 0x80000 | 0 | missing | `missing` |
| kernel | 0x730000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0xf30000 | 0x10000 | 1 | 19328 | `f469716d6f9df3d30058b4b5744436968fa71b3563698133e96bae63ec4ed7dc` |
| dtb1 | 0xf40000 | 0x10000 | 0 | missing | `missing` |
| userapp0 | 0xf50000 | 0xd00000 | 1 | 10217532 | `74520e3b6d2c013443d8c08100449f68e9131dcc2dbccd76101a60c6d413f0b3` |
| userapp1 | 0x1c50000 | 0xd00000 | 0 | missing | `missing` |
| uiapp | 0x2950000 | 0xf00000 | 1 | 15146680 | `aac502436e93f2f21baea2576db3af0f6d92d619756ca1c5e966afdac3c5c8e2` |
| a7_rtos | 0x3850000 | 0x600000 | 1 | 4776124 | `d579f1e478f24ae0744f11deaa04b3bb466eba67d8f50896ba6102d84c8cf973` |

## mini: `extracted/Firmware_固件/AvatarMini_Gnd_39.44.18.img`

- Container SHA-256: `e30324867b05e2a6185133c049474066de8ad41e0482a9627d8c5910ce076628`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x10000 | 0x200000 | 0 | missing | `missing` |
| logo | 0x210000 | 0x380000 | 0 | missing | `missing` |
| env0 | 0x590000 | 0x10000 | 1 | 27939 | `1748f4c0ffc85110fad3263d57fefd9800bfbc2442edf16966f53c73bff2741f` |
| env1 | 0x5a0000 | 0x10000 | 0 | missing | `missing` |
| optee0 | 0x5b0000 | 0x40000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x5f0000 | 0x40000 | 0 | missing | `missing` |
| uboot0 | 0x630000 | 0x80000 | 1 | 503904 | `97ffa4af38ecc1969aa92403c7aa5ad1c4fb761cbb034be512a92b59ed00b0f8` |
| uboot1 | 0x6b0000 | 0x80000 | 0 | missing | `missing` |
| kernel | 0x730000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0xf30000 | 0x10000 | 1 | 19328 | `f469716d6f9df3d30058b4b5744436968fa71b3563698133e96bae63ec4ed7dc` |
| dtb1 | 0xf40000 | 0x10000 | 0 | missing | `missing` |
| userapp0 | 0xf50000 | 0xd00000 | 1 | 10216484 | `62d119ed50f7d036d11102b87adbf66249d5eaa37ea322a19a7128f516b31560` |
| userapp1 | 0x1c50000 | 0xd00000 | 0 | missing | `missing` |
| uiapp | 0x2950000 | 0xf00000 | 1 | 15146680 | `b90d07ec9e4d944ee30cac65c732dcd0a576d1a4f08906ee62d8996d64bc2e4b` |
| a7_rtos | 0x3850000 | 0x600000 | 1 | 4776124 | `544ea077ee61a9ae9c066b107d0aaab391231215d9e5a110bff859ef6cb3ea6b` |

## se: `extracted/Firmware_固件/AvatarSE_Gnd_39.44.18.img`

- Container SHA-256: `4fcbdd904f557d7fad24e39e6b274677cba82f3c612bb48f7daabc90aff03ad1`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x10000 | 0x200000 | 0 | missing | `missing` |
| logo | 0x210000 | 0x380000 | 0 | missing | `missing` |
| env0 | 0x590000 | 0x10000 | 1 | 27939 | `1748f4c0ffc85110fad3263d57fefd9800bfbc2442edf16966f53c73bff2741f` |
| env1 | 0x5a0000 | 0x10000 | 0 | missing | `missing` |
| optee0 | 0x5b0000 | 0x40000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x5f0000 | 0x40000 | 0 | missing | `missing` |
| uboot0 | 0x630000 | 0x80000 | 1 | 503904 | `244e807a058313e0306a956ef335d9cd8fcae51d9632efc8a0577b8264ee05e9` |
| uboot1 | 0x6b0000 | 0x80000 | 0 | missing | `missing` |
| kernel | 0x730000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0xf30000 | 0x10000 | 1 | 19300 | `a657cf94161f166cb610510838818c4cd439613b5b0eda83f8aa3b0c85386784` |
| dtb1 | 0xf40000 | 0x10000 | 0 | missing | `missing` |
| userapp0 | 0xf50000 | 0xd00000 | 1 | 8701492 | `8ee4f5137a106562eb32976fe7b7ba0b3814fcbf3a180887263621ecb2a796df` |
| userapp1 | 0x1c50000 | 0xd00000 | 0 | missing | `missing` |
| uiapp | 0x2950000 | 0xf00000 | 1 | 15146680 | `5efbf74e476359940951d7592e03a2d2f21edda999724b8d8b20550286fbbc79` |
| a7_rtos | 0x3850000 | 0x600000 | 1 | 4776124 | `d3d6ed9ddebde070cd232212d5dc7b8d5f99e2db4f2b05c418f89802973463a6` |

## sky: `extracted/Firmware_固件/Avatar_Sky_39.44.18.img`

- Container SHA-256: `d764a02b36da0764539f5715ab4b13687b2ddb56cf2cb2e9c75343019e78c67b`
- SDK: `sirius-0.0.0.1`; header v4; compressed=1

| Partition | Flash offset | Declared length | Upgrade | Payload bytes | Payload SHA-256 |
|---|---:|---:|---:|---:|---|
| factory | 0x80000 | 0x400000 | 0 | missing | `missing` |
| env0 | 0x480000 | 0x80000 | 1 | 28763 | `bb468741aba26fe48b958841c9964b7ae63c31ac02e597b4483fa7836d49b83c` |
| env1 | 0x500000 | 0x80000 | 0 | missing | `missing` |
| optee0 | 0x580000 | 0x80000 | 1 | 153184 | `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f` |
| optee1 | 0x600000 | 0x80000 | 0 | missing | `missing` |
| uboot0 | 0x680000 | 0x80000 | 1 | 388224 | `0444ca36c3ed0b594b94de18531c4c11608e2105a1a640073087c6156a997bdc` |
| uboot1 | 0x700000 | 0x80000 | 0 | missing | `missing` |
| kernel0 | 0x780000 | 0x800000 | 1 | 7726704 | `1a1a6669c8e8651a9639c848dd26a5e607ae27a705790c122ea96a403b61d637` |
| kernel1 | 0xf80000 | 0x800000 | 0 | missing | `missing` |
| dtb0 | 0x1780000 | 0x80000 | 0 | missing | `missing` |
| dtb1 | 0x1800000 | 0x80000 | 0 | missing | `missing` |
| userapp0 | 0x1880000 | 0x8000000 | 1 | 47517696 | `30f0fca783dc17f0a9cd1e1fb5d54a33bdd1440e5370d1cf6505c7e64e500e8b` |
| userapp1 | 0x9880000 | 0x8000000 | 0 | missing | `missing` |
| a7_rtos0 | 0x11880000 | 0xa00000 | 1 | 4890428 | `0b8e345d95ad5fe0eb88c3bfcb9796cd0bc68eec307e44c8215d8f2464997076` |
| a7_rtos1 | 0x12280000 | 0xa00000 | 0 | missing | `missing` |
| record | 0x12c80000 | 0x400 | 0 | missing | `missing` |

## Byte-identical payloads across all images that contain them

- `optee0`: v1, x, lite, mini, se, sky — `4e6919dd17f4ef59a0c641d612cbe69ab7605bc6abae0964379526fb96a8648f`
