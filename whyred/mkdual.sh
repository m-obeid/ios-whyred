#!/bin/bash
# Build a boot image with a boot menu: Linux (the given stock boot.img) or XNU.
#
#   CMDLINE="..." WHYRED_EXTENTS=... [WHYRED_NATIVE=1 WHYRED_GPU_POOL=128] whyred/mkdual.sh KERNEL LINUX_BOOT_IMG
#
# Same XNU inputs as mkboot.sh (kernel, ADT settings, boot-args, no RAM disk). Output:
# whyred/out/dual-boot.img. Test with fastboot boot before flashing it to the boot partition.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/whyred/out
KERNEL=${1:?usage: mkdual.sh KERNEL LINUX_BOOT_IMG}
LINUX=${2:?usage: mkdual.sh KERNEL LINUX_BOOT_IMG}
CMDLINE=${CMDLINE:?set CMDLINE to the XNU boot-args}
python3 "$ROOT/whyred/tools/mkadt_whyred.py" "$OUT/whyred.adt"
python3 "$ROOT/tools/mkpayload.py" "$KERNEL" "$OUT/whyred.adt" "$OUT/payload.bin" --cmdline "$CMDLINE"
BOOT_MENU=1 "$ROOT/whyred/shim/build.sh" >/dev/null
python3 "$ROOT/whyred/tools/mkdual.py" "$ROOT/whyred/shim/out/Image" "$LINUX" "$OUT/payload.bin" "$OUT/dual-boot.img"
ls -l "$OUT/dual-boot.img"
echo "boot-args: $CMDLINE"
echo "fastboot boot $OUT/dual-boot.img"
