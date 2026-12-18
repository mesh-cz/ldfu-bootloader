#!/usr/bin/env bash
# LDFU size report: builds the LDFU (radio + USB) bootloader for each board
# and writes a Markdown table of flash use.
#
#   tools/ldfu_size_report.sh [board ...]        (default: LDFU boards)
#
# Output: size-report.md and _bin/<board>-ldfu/ artifacts.
set -u

BOARDS=("$@")
if [ ${#BOARDS[@]} -eq 0 ]; then
  BOARDS=(heltec_t114 wiscore_rak4631_board xiao_nrf52840_ble xiao_nrf52840_ble_sense
          promicro_nrf52840 yomamesh_e22p albamesh_e22p sensecap_solar_p1)
fi

# Bootloader code region: 0xF4000 .. 0xFE000 - 2 KiB (bootloader config page).
BUDGET=$((0xFE000 - 0xF4000 - 2048))
SIZE=${CROSS_COMPILE:-arm-none-eabi-}size
OUT=size-report.md
LOGDIR=_build/logs
mkdir -p "$LOGDIR"
FAIL=0

used_bytes() {   # text + data of an ELF
  "$SIZE" -A "$1" | awk '$1==".text"||$1==".data"||$1==".fs_data_out"||$1==".ARM.exidx"{s+=$2} END{print s+0}'
}

{
  echo "# LDFU bootloader size report"
  echo
  echo "Budget (bootloader code region 0xF4000-0xFD800): **${BUDGET} B**"
  echo
  echo "| Board | LDFU (radio+USB) | LDFU free | LDFU radio code (ldfu_*.o) |"
  echo "|---|---:|---:|---:|"
} > "$OUT"

for b in "${BOARDS[@]}"; do
  row="| \`$b\` "
  log="$LOGDIR/$b-ldfu.log"
  echo "::group::$b (ldfu)"
  if make BOARD="$b" -j"$(nproc)" all > "$log" 2>&1 && make BOARD="$b" copy-artifact >> "$log" 2>&1; then
    dir="_build/build-$b-ldfu"
    elf=$(ls "$dir"/*.out | head -1)
    u=$(used_bytes "$elf")
    radio=0
    for o in "$dir"/ldfu_*.o; do
      [ -f "$o" ] && radio=$((radio + $("$SIZE" "$o" | awk 'NR==2{print $1+$2}')))
    done
    row+="| $u B | $((BUDGET - u)) B | $radio B "
    tail -3 "$log"
  else
    over=$(grep -o "overflowed by [0-9]* bytes" "$log" | head -1)
    row+="| FAIL${over:+ ($over)} | - | - "
    FAIL=1
    tail -40 "$log"
  fi
  echo "::endgroup::"
  echo "$row|" >> "$OUT"
done

{
  echo
  echo "_Sizes are .text + .data of the linked ELF. \"LDFU radio code\" is the object size before linking (upper bound)._"
} >> "$OUT"

cat "$OUT"
exit $FAIL
