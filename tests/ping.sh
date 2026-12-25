#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Ping test, both ends, without a sound card (transmissions go to files with
# --tx-file, so nothing keys a rig):
#   1. W1ABC's PING burst (seq 0), rendered with --tx-test-ping;
#   2. PY2SDR receives it on --stdin and answers with an ACK (to a file);
#   3. W1ABC pings PY2SDR (--ping, seq 0) and receives that ACK on --stdin: the
#      verified decode must accept it, and the SOUND it sent must be the same
#      audio as in step 1;
#   4. W1ABC pings again with only silence coming back: the ping is seq 0 again
#      (the PING counter is not kept across runs), and "no answer" after the
#      reply window (5 s);
#   5. frames: W1ABC's frame to PY2SDR, received twice (the second is a repeat,
#      not shown again), answered with an ACK; W1ABC sends it with --send and
#      receives that ACK;
#   6. W1ABC sends a frame with only silence coming back: "no ACK", and the
#      frame is not repeated (no automatic repeats).
#
# The test streams are read faster than real time, so the sends use
# --no-tx-wait: no 2 s clear time or random wait before them (dcd.sh tests
# those in real time).
#
# Usage: ping.sh /path/to/macuco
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
silence() { head -c $(( $1 * 4 )) /dev/zero; } # N samples of float32 zeros
# Forget the saved sequence counter for PY2SDR ([seq] PY2SDR=N), so the next
# frame to it is seq 0.
reset_seq() { sed -i '/^PY2SDR=/d' "$XDG_CONFIG_HOME/macuco/macuco.conf"; }

"$MACUCO" --call W1ABC --grid FN31pr --to PY2SDR --seq 0 --tx-test-ping > "$TMP/sound.f32" 2>/dev/null
{ silence 4000; cat "$TMP/sound.f32"; silence 8000; } > "$TMP/rx1.f32"
"$MACUCO" --stdin --call PY2SDR --grid GG56tv --tx-file "$TMP/ack.f32" --quit-on-eof --debug \
  < "$TMP/rx1.f32" > "$TMP/log1" 2>&1
expect "$TMP/log1" "burst PING W1ABC->PY2SDR seq=0 grid=FN31pr" "PY2SDR decodes W1ABC's PING, with its grid"
expect "$TMP/log1" "ACK sent PY2SDR->W1ABC seq=0" "PY2SDR answers with an ACK"

{ silence 4000; cat "$TMP/ack.f32"; silence 8000; } > "$TMP/rx2.f32"
"$MACUCO" --stdin --call W1ABC --grid FN31pr --ping PY2SDR --no-tx-wait --tx-file "$TMP/sound2.f32" \
  --quit-on-eof --debug < "$TMP/rx2.f32" > "$TMP/log2" 2>&1
expect "$TMP/log2" "burst ACK PY2SDR->W1ABC seq=0 grid=GG56tv" "W1ABC decodes PY2SDR's ACK, with its grid"
expect "$TMP/log2" "PING W1ABC->PY2SDR seq=0: ACK from PY2SDR" "W1ABC's ping is answered"
if cmp -s "$TMP/sound.f32" "$TMP/sound2.f32"; then echo "PASS: --ping sends the same PING as --tx-test-ping"
else echo "FAIL: --ping audio differs from --tx-test-ping"; fail=1; fi

# The PING counter is not kept across runs: W1ABC's next ping is seq 0 again.
silence 16000 > "$TMP/rx3.f32"
"$MACUCO" --stdin --call W1ABC --grid FN31pr --ping PY2SDR --no-tx-wait --tx-file "$TMP/sound3.f32" \
  --quit-on-eof --debug < "$TMP/rx3.f32" > "$TMP/log3" 2>&1
expect "$TMP/log3" "PING sent W1ABC->PY2SDR seq=0" "the PING counter starts at 0 in each run"
expect "$TMP/log3" "PING W1ABC->PY2SDR seq=0: no answer" "a ping with no ACK ends with no answer"

# 5. Frames.
"$MACUCO" --tx-test "hello PY2SDR" --call W1ABC --grid FN31pr --to PY2SDR --seq 0 > "$TMP/frame.f32" 2>/dev/null
{ silence 4000; cat "$TMP/frame.f32"; silence 8000; cat "$TMP/frame.f32"; silence 8000; } > "$TMP/rx4.f32"
"$MACUCO" --stdin --call PY2SDR --grid GG56tv --tx-file "$TMP/fack.f32" --quit-on-eof --debug \
  < "$TMP/rx4.f32" > "$TMP/log4" 2>&1
expect "$TMP/log4" "a repeat, not shown again" "PY2SDR recognizes the second copy as a repeat"
expect "$TMP/log4" "ACK sent PY2SDR->W1ABC seq=0" "PY2SDR answers the frame with an ACK"
{ silence 4000; cat "$TMP/fack.f32"; silence 8000; } > "$TMP/rx5.f32"
reset_seq
"$MACUCO" --stdin --call W1ABC --grid FN31pr --send PY2SDR "hello PY2SDR" --no-tx-wait --tx-file "$TMP/frame2.f32" \
  --quit-on-eof --debug < "$TMP/rx5.f32" > "$TMP/log5" 2>&1
expect "$TMP/log5" "FRAME W1ABC->PY2SDR seq=0: ACK from PY2SDR" "W1ABC's frame is acknowledged"
if cmp -s "$TMP/frame.f32" "$TMP/frame2.f32"; then echo "PASS: --send sends the same frame as --tx-test"
else echo "FAIL: --send audio differs from --tx-test"; fail=1; fi

# 6. A frame without an ACK.
reset_seq
"$MACUCO" --stdin --call W1ABC --grid FN31pr --send PY2SDR "hello PY2SDR" --no-tx-wait --tx-file "$TMP/frame3.f32" \
  --quit-on-eof --debug < "$TMP/rx3.f32" > "$TMP/log6" 2>&1
expect "$TMP/log6" "FRAME W1ABC->PY2SDR seq=0: no ACK" "a frame without an ACK ends with no ACK"
if [ "$(stat -c%s "$TMP/frame3.f32")" -eq "$(stat -c%s "$TMP/frame.f32")" ]; then
  echo "PASS: one transmission: the frame is not repeated"
else echo "FAIL: expected one transmission of the frame"; fail=1; fi

exit $fail
