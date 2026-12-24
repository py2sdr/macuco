#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Carrier detect (DCD) and the channel gate, in real time (about 45 s): the
# receive audio is fed at 8000 samples/s, one second at a time, while W1ABC
# pings PY2SDR at start (--ping, to a file with --tx-file):
#   1. another station's CQ frame on the air: the DCD goes busy, and the PING
#      waits until the frame has ended, 2 s clear and the random 0-5 s;
#   2. a 1500 Hz carrier on the air: the DCD stays clear, and the PING goes
#      after the 2 s clear time and the random wait only.
#
# Usage: dcd.sh /path/to/macuco   (needs python3 for the carrier)
set -eu
MACUCO=$1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data" QT_QPA_PLATFORM=offscreen

fail=0
expect() # file, pattern, description
{
  if grep -q "$2" "$1"; then echo "PASS: $3"; else echo "FAIL: $3"; sed 's/^/  /' "$1"; fail=1; fi
}
# The PING's wait, from "TX start: PING ... waited N.N s", within [min, max] s.
waited() # file, min, max, description
{
  w=$(sed -n 's/.*TX start: PING .*, waited \([0-9.]*\) s.*/\1/p' "$1")
  if [ -n "$w" ] && awk -v w="$w" -v a="$2" -v b="$3" 'BEGIN { exit !(w >= a && w <= b) }'; then
    echo "PASS: $4 (waited $w s)"
  else
    echo "FAIL: $4 (waited '${w}' s, expected $2 to $3 s)"; sed 's/^/  /' "$1"; fail=1
  fi
}
silence() { head -c $(( $1 * 4 )) /dev/zero; } # N samples of float32 zeros
# Feed a float32 file at real-time speed: 32000 bytes (1 s) per second.
pace()
{
  n=$(( ($(stat -c%s "$1") + 31999) / 32000 ))
  i=0
  while [ $i -lt $n ]; do
    dd if="$1" bs=32000 skip=$i count=1 2>/dev/null
    sleep 1
    i=$((i + 1))
  done
}

# 1. A CQ from K1XYZ 0.5 s into the stream, 14.16 s long, then 10 s of silence.
"$MACUCO" --tx-test "CQ test" --call K1XYZ --grid FN42aa --to CQ --seq 0 > "$TMP/cq.f32" 2>/dev/null
{ silence 4000; cat "$TMP/cq.f32"; silence 80000; } > "$TMP/rx1.f32"
pace "$TMP/rx1.f32" | "$MACUCO" --stdin --call W1ABC --grid FN31pr --ping PY2SDR --tx-file "$TMP/p1.f32" \
  --quit-on-eof --debug > "$TMP/log1" 2>&1
expect "$TMP/log1" "DCD busy (frame)" "the CQ frame makes the DCD busy"
expect "$TMP/log1" "DCD clear (frame)" "and clear at its end"
expect "$TMP/log1" "TX start: PING to PY2SDR seq=0, waited .*, DCD clear" "the PING goes out with the DCD clear"
# Busy from about 1.3 s to 14.8 s after the start, then 2 s clear and 0-5 s.
waited "$TMP/log1" 15.5 23 "the PING waits for the frame, the clear time and the random wait"

# 2. A 1500 Hz carrier, 12 s.
python3 -c '
import math, struct, sys
sys.stdout.buffer.write(b"".join(struct.pack("<f", 0.3 * math.sin(2 * math.pi * 1500 * i / 8000)) for i in range(96000)))
' > "$TMP/rx2.f32"
pace "$TMP/rx2.f32" | "$MACUCO" --stdin --call W1ABC --grid FN31pr --ping PY2SDR --tx-file "$TMP/p2.f32" \
  --quit-on-eof --debug > "$TMP/log2" 2>&1
if grep -q "DCD busy" "$TMP/log2"; then echo "FAIL: a carrier makes the DCD busy"; fail=1
else echo "PASS: a carrier leaves the DCD clear"; fi
waited "$TMP/log2" 2 7.5 "the PING waits only the clear time and the random wait"

exit $fail
