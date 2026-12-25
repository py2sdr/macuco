#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Inhambu test: transmitting through the serial transmitter, with a stand-in
# for its firmware on a pseudo-terminal (fake-inhambu.py). No --tx-file here,
# so Inhambu is used; nothing reaches a sound card, a radio or a real board.
#   1. PY2SDR answers W1ABC's PING with an ACK through Inhambu: F (the dial,
#      7,044,000 Hz, + 1500 Hz) first, then one 192-symbol line;
#   2. W1ABC sends a frame through Inhambu: one 1416-symbol line, 'C' first;
#   3. the board refuses the frequency: nothing is sent after F.
#
# Usage: inhambu.sh /path/to/macuco
set -eu
MACUCO=$1
HERE=$(dirname "$0")
TMP=$(mktemp -d)
FAKE=""
cleanup() { [ -n "$FAKE" ] && kill "$FAKE" 2>/dev/null; rm -rf "$TMP"; }
trap cleanup EXIT
export XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data" QT_QPA_PLATFORM=offscreen

fail=0
expect() # file, pattern, description
{
  if grep -q "$2" "$1"; then echo "PASS: $3"; else echo "FAIL: $3"; sed 's/^/  /' "$1"; fail=1; fi
}
silence() { head -c $(( $1 * 4 )) /dev/zero; } # N samples of float32 zeros

# Start the stand-in (mode: "" or --reject-freq) and point the settings at it.
start_fake()
{
  [ -n "$FAKE" ] && kill "$FAKE" 2>/dev/null
  rm -f "$TMP/pty"
  python3 "$HERE/fake-inhambu.py" "$TMP/pty" "$TMP/board.log" "$@" &
  FAKE=$!
  while [ ! -s "$TMP/pty" ]; do sleep 0.1; done
  mkdir -p "$XDG_CONFIG_HOME/macuco"
  printf '[tx]\noutput=inhambu\ninhambuPort=%s\n' "$(cat "$TMP/pty")" > "$XDG_CONFIG_HOME/macuco/macuco.conf"
}
# Length of the first symbol line the board received (lines of C/0-3 only).
first_line_len() { grep -m1 -E '^[C0-3]+$' "$TMP/board.log" | tr -d '\n' | wc -c; }

# 1. An ACK through Inhambu.
"$MACUCO" --call W1ABC --grid FN31pr --to PY2SDR --seq 0 --tx-test-ping > "$TMP/sound.f32" 2>/dev/null
{ silence 4000; cat "$TMP/sound.f32"; silence 8000; } > "$TMP/rx1.f32"
start_fake
"$MACUCO" --stdin --call PY2SDR --grid GG56tv --quit-on-eof --debug < "$TMP/rx1.f32" > "$TMP/log1" 2>&1
expect "$TMP/log1" "ACK sent PY2SDR->W1ABC seq=0" "PY2SDR answers the PING with an ACK"
expect "$TMP/board.log" "^F7045500$" "Inhambu gets F7045500 (dial 7,044,000 Hz + 1500 Hz)"
if [ "$(head -1 "$TMP/board.log")" = "F7045500" ] && [ "$(first_line_len)" -eq 192 ]; then
  echo "PASS: F first, then one 192-symbol burst line"
else echo "FAIL: expected F, then a 192-symbol line"; sed 's/^\(.\{60\}\).*/\1.../;s/^/  /' "$TMP/board.log"; fail=1; fi

# 2. A frame through Inhambu (no ACK comes back: the first transmission is enough).
start_fake
silence 8000 > "$TMP/rx2.f32"
timeout 60 "$MACUCO" --stdin --call W1ABC --grid FN31pr --send PY2SDR "hello PY2SDR" \
  --quit-on-eof --debug < "$TMP/rx2.f32" > "$TMP/log2" 2>&1 || true
if [ "$(first_line_len)" -eq 1416 ] && grep -m1 -E '^[C0-3]+$' "$TMP/board.log" | grep -q '^CCCCCCCC'; then
  echo "PASS: a frame is one 1416-symbol line, starting with the acquisition tone"
else echo "FAIL: expected a 1416-symbol frame line"; fail=1; fi

# 3. The frequency refused: no symbols follow.
start_fake --reject-freq
"$MACUCO" --stdin --call PY2SDR --grid GG56tv --quit-on-eof --debug < "$TMP/rx1.f32" > "$TMP/log3" 2>&1
expect "$TMP/log3" "Inhambu refused 7,045,500 Hz" "a refused frequency is reported"
if grep -q -E '^[C0-3]+$' "$TMP/board.log"; then echo "FAIL: symbols were sent after a refused F"; fail=1
else echo "PASS: nothing is sent after a refused F"; fi

exit $fail
