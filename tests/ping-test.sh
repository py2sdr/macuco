#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Ping test over a simulated HF channel: repeats a ping exchange between two
# stations, each direction through ep4v2's channelsim with its own seed:
#
#   FROM's SOUND burst -> channel -> TO's Macuco, which answers with an ACK
#   TO's ACK           -> channel -> FROM's Macuco, which sent the ping
#
# and prints one line per trial and a summary: how often TO decoded the SOUND,
# how often FROM confirmed the ACK (and how many of those only by the verified
# decode), the Es/N0 each end measured and the report the ACK carried.
#
# Both Macucos run headless with throwaway config and data directories (your
# saved station and Trace logs are not touched), and every transmission goes to
# a file (--tx-file): nothing is played on the sound card.
#
# The SNR is that of the burst itself, in 2500 Hz (Es/N0 = SNR + 14.0 dB):
# channelsim sets the noise from the whole input, silence included, so the
# script asks it for the SNR that gives the stated value for the burst.
#
# Usage: tests/ping-test.sh [options]
#   -n N         number of trials (default 20)
#   --type TYPE  channelsim channel: awgn, good, moderate, poor, flat (default poor)
#   --snr DB     SNR of the bursts in 2500 Hz (default -3 dB)
#   --clean      no channel: the audio goes straight to Macuco
#   --real-time  feed the audio at 8000 samples/s (needs pv); default: as fast
#                as possible. The ACK delay and the reply window are timed in
#                real time either way.
#   --from CALL/GRID  the station that pings (default W1ABC/FN31pr)
#   --to CALL/GRID    the station that answers (default PY2SDR/GG56tv)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
MACUCO="$HERE/../build/macuco"
CHANNELSIM="$HERE/../../ep4v2/build/channelsim"
N=20
TYPE=poor
SNR=-3
CLEAN=0
REALTIME=0
FROM=W1ABC FROM_GRID=FN31pr
TO=PY2SDR TO_GRID=GG56tv
while [ $# -gt 0 ]; do
  case $1 in
    -n) N=$2; shift ;;
    --type) TYPE=$2; shift ;;
    --snr) SNR=$2; shift ;;
    --clean) CLEAN=1 ;;
    --real-time) REALTIME=1 ;;
    --from) FROM=${2%/*}; FROM_GRID=${2#*/}; shift ;;
    --to) TO=${2%/*}; TO_GRID=${2#*/}; shift ;;
    *) echo "unknown option: $1" >&2; exit 1 ;;
  esac
  shift
done
[ -x "$MACUCO" ] || { echo "missing $MACUCO (build Macuco first)" >&2; exit 1; }
[ $CLEAN = 1 ] || [ -x "$CHANNELSIM" ] || { echo "missing $CHANNELSIM (build ep4v2 first, or use --clean)" >&2; exit 1; }
[ $REALTIME = 0 ] || command -v pv >/dev/null || { echo "--real-time needs pv" >&2; exit 1; }

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export XDG_CONFIG_HOME="$TMP/config" XDG_DATA_HOME="$TMP/data" QT_QPA_PLATFORM=offscreen

silence() { head -c $(( $1 * 4 )) /dev/zero; } # N samples of float32 zeros
# A burst with 0.5 s of silence before it and 1 s after.
pad() { silence 4000; cat "$1"; silence 8000; }

# channel IN OUT SEED
channel()
{
  if [ $CLEAN = 1 ]; then
    cp "$1" "$2"
    return
  fi
  snr=$(python3 -c "import numpy as np,sys; a=np.fromfile(sys.argv[1],dtype='float32').astype('float64'); \
print('%.3f' % ($SNR - 10*np.log10(0.5/np.mean(a**2))))" "$1")
  "$CHANNELSIM" --type "$TYPE" --snr "$snr" --seed "$3" < "$1" > "$2" 2>/dev/null
}

feed() { if [ $REALTIME = 1 ]; then pv -qL 32000 < "$1"; else cat "$1"; fi; }

# FROM's ping is seq 0: its saved sequence counter is removed before each run.
"$MACUCO" --call "$FROM" --grid "$FROM_GRID" --to "$TO" --seq 0 --tx-test-ping > "$TMP/sound.f32" 2>/dev/null
pad "$TMP/sound.f32" > "$TMP/sound.pad"

if [ $CLEAN = 1 ]; then chan="no channel"; else chan="$TYPE, SNR $SNR dB (Es/N0 $(echo "$SNR + 14" | bc) dB)"; fi
echo "$N pings, $FROM -> $TO, $chan"
echo "trial  at $TO: PING Es/N0, ACK report   at $FROM: result"

i=1
while [ "$i" -le "$N" ]; do
  # TO receives the SOUND and, if it decodes it, answers into ack.f32.
  channel "$TMP/sound.pad" "$TMP/rx1.f32" $(( 2 * i ))
  feed "$TMP/rx1.f32" | "$MACUCO" --stdin --call "$TO" --grid "$TO_GRID" --tx-file "$TMP/ack.f32" \
    --quit-on-eof --debug > "$TMP/log.to" 2>&1
  esn0_to=$(sed -n "s/.*burst PING $FROM->$TO seq=0 .*Es\/N0 \([-0-9.]*\) dB.*/\1/p" "$TMP/log.to" | head -1)
  report=$(sed -n "s/.*ACK sent $TO->$FROM seq=0 report=\(.*\)$/\1/p" "$TMP/log.to" | head -1)

  if [ -s "$TMP/ack.f32" ]; then
    # FROM pings TO and receives the ACK.
    pad "$TMP/ack.f32" > "$TMP/ack.pad"
    sed -i '/^txSeq=/d' "$XDG_CONFIG_HOME/macuco/macuco.conf"
    channel "$TMP/ack.pad" "$TMP/rx2.f32" $(( 2 * i + 1 ))
    feed "$TMP/rx2.f32" | "$MACUCO" --stdin --call "$FROM" --grid "$FROM_GRID" --ping "$TO" --tx-file "$TMP/ping.f32" \
      --quit-on-eof --debug > "$TMP/log.from" 2>&1
    result=$(sed -n "s/.*PING $FROM->$TO seq=0: //p" "$TMP/log.from" | head -1)
    grep -q "burst ACK.*(verified decode)" "$TMP/log.from" && result="$result [verified decode only]"
  else
    result="no ACK sent"
  fi
  if [ -n "$esn0_to" ]; then at_to="PING $esn0_to dB, ACK $report"; else at_to="PING not decoded"; fi
  printf "%5d  %-30s  %s\n" "$i" "$at_to" "${result:-no result}"
  echo "$i|${esn0_to}|${result}" >> "$TMP/results"
  i=$(( i + 1 ))
done

awk -F'|' -v n="$N" -v to="$TO" -v from="$FROM" '
  $2 != ""            { snd++; es += $2 }
  $3 ~ /^ACK from/    { ack++; if (match($3, /here [-0-9.]+ dB/)) here += substr($3, RSTART + 5, RLENGTH - 8) }
  $3 ~ /verified decode only/ { ver++ }
  END {
    printf "\n%s decoded the SOUND: %d of %d (%d%%)", to, snd, n, 100 * snd / n
    if (snd) printf ", mean Es/N0 %.1f dB", es / snd
    printf "\n%s confirmed the ACK: %d of %d (%d%%)", from, ack, n, 100 * ack / n
    if (ack) printf ", mean Es/N0 %.1f dB; %d by the verified decode only", here / ack, ver
    printf "\n"
  }' "$TMP/results"
