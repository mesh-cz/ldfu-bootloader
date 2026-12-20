#!/bin/sh
# LDFU simulator: copies the session code of the LDFU updater into updater/.
# The simulator builds that copy, so CI needs no second repository.
# Usage: ./sync_updater.sh [path to ldfu-updater/updater/src]   (default: ../../../ldfu-updater/updater/src)
#        ./sync_updater.sh --check [path]   only compares, exit 1 when they differ
# The updater's ldfu_sha256.c/.h must equal the bootloader's (src/ldfu/): the
# simulator builds the bootloader's copy for both sides.
set -e
cd "$(dirname "$0")"
check=0
if [ "$1" = "--check" ]; then check=1; shift; fi
src="${1:-../../../ldfu-updater/updater/src}"
files="session.cpp session.h scan.cpp scan.h config.h util.h store.h display.h history.h radio.h"
status=0
for f in $files; do
  if [ $check = 1 ]; then
    cmp -s "$src/$f" "updater/$f" || { echo "differs: $f"; status=1; }
  else
    cp "$src/$f" "updater/$f"
  fi
done
for f in ldfu_sha256.c ldfu_sha256.h; do
  cmp -s "$src/$f" "../../src/ldfu/$f" || { echo "differs from the bootloader: $f"; status=1; }
done
[ $check = 1 ] && [ $status = 0 ] && echo "updater/ matches $src"
exit $status
