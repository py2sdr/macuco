#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Round-trip test: render a message with `macuco --tx-test`, decode the audio
# with `macuco --stdin`, and check the decoded text matches the original exactly
# (frames rejoined in order). Covers multi-frame messages with a UTF-8 character
# on the 112-byte frame boundary, which must not be cut in half.
#
# Runs with throwaway config/data dirs, so it never touches the user's stored
# station identity or trace logs. The receiver ACKs the frames to W1ABC; the
# ACKs go to a file (--tx-file), never to the sound card.
#
# Usage: roundtrip.sh /path/to/macuco
set -eu
MACUCO=$1
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data" QT_QPA_PLATFORM=offscreen

fail=0
check() # message, description
{
  got=$("$MACUCO" --call PY2SDR --grid GG56tv --to W1ABC --tx-test "$1" 2>/dev/null \
        | "$MACUCO" --stdin --call W1ABC --grid FN31pr --tx-file "$TMP/ack.f32" --quit-on-eof --debug 2>&1 \
        | sed -n 's/.*PY2SDR->W1ABC seq=[0-9]* [A-Z]* "\(.*\)"   (.*)$/\1/p' | tr -d '\n')
  if [ "$got" = "$1" ]; then
    echo "PASS: $2"
  else
    echo "FAIL: $2"
    echo "  sent: $1"
    echo "  got:  $got"
    fail=1
  fi
}

a() { printf "%0${1}d" 0 | tr 0 a; } # a run of N 'a'
CCED=$(printf '\303\247') # c-cedilla (2 bytes)
ATIL=$(printf '\303\243') # a-tilde (2 bytes)
EURO=$(printf '\342\202\254') # euro sign (3 bytes)

check "PY2SDR de W1ABC gm 599" "single-frame ASCII"
check "$(a 111)${CCED}${ATIL}o ok" "2-byte character on the frame boundary"
check "$(a 110)${EURO}x" "3-byte character on the frame boundary"
LONG=""
for i in 1 2 3 4 5 6; do LONG="${LONG}recep${CCED}${ATIL}o boa em S${ATIL}o Paulo ${EURO}${i}, "; done
check "$LONG" "multi-frame text with accents throughout"

exit $fail
