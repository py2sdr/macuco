#!/bin/sh
# Author: Edson Pereira (PY2SDR).
# Monitor test: renders every frame listed in a frames file (default
# tests/monitor-frames.txt: FROM TO LOCATOR message) with `macuco --tx-test`,
# with a short silence between frames, passes the audio through ep4v2's
# channelsim (ITU poor channel by default) and plays it into a running
# `macuco --stdin` in real time, so the Monitor's views and its pane can be
# tried while frames arrive. Each sender's frames get sequence numbers 1, 2, ...
#
# The receiving Macuco uses your saved callsign and settings; its Trace goes to
# your normal daily log. Its transmissions (the ACKs to frames addressed to
# you) go to a temporary file (--tx-file), never to the sound card.
#
# Usage: tests/monitor-test.sh [options] [frames-file]
#   --fast       no real-time pacing (decode as fast as possible)
#   --type TYPE  channelsim channel: awgn, good, moderate, poor (default poor)
#   --snr DB     channelsim SNR in 2500 Hz (default 0 dB)
#   --clean      no channel: the audio goes straight to Macuco
#   --gap S      seconds of silence between frames (default 2)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
MACUCO="$HERE/../build/macuco"
CHANNELSIM="$HERE/../../ep4v2/build/channelsim"
FILE="$HERE/monitor-frames.txt"
FAST=0
TYPE=poor
SNR=0
CLEAN=0
GAP=2
while [ $# -gt 0 ]; do
  case $1 in
    --fast) FAST=1 ;;
    --type) TYPE=$2; shift ;;
    --snr) SNR=$2; shift ;;
    --clean) CLEAN=1 ;;
    --gap) GAP=$2; shift ;;
    -*) echo "unknown option: $1" >&2; exit 1 ;;
    *) FILE=$1 ;;
  esac
  shift
done

# float32 zeros are all-zero bytes: 8000 samples/s x 4 bytes.
silence() { head -c $((GAP * 32000)) /dev/zero; }

render()
{
  silence
  grep -v '^[[:space:]]*\(#\|$\)' "$FILE" | while read -r from to grid text; do
    # Next sequence number for this sender (a shell variable per callsign,
    # with characters such as / replaced).
    key=$(printf '%s' "$from" | tr -c 'A-Za-z0-9' _)
    seq=$(( $(eval echo "\${seq_$key:-0}") + 1 ))
    eval "seq_$key=$seq"
    echo "frame: $from > $to seq $seq: $text" >&2
    "$MACUCO" --tx-test "$text" --call "$from" --to "$to" --grid "$grid" --seq "$seq" 2>/dev/null
    silence
  done
}

pace()    { if [ $FAST = 1 ]; then cat; else pv -qL 32000; fi; }
channel() { if [ $CLEAN = 0 ]; then "$CHANNELSIM" --type "$TYPE" --snr "$SNR" 2>/dev/null; else cat; fi; }

TXFILE=$(mktemp)
trap 'rm -f "$TXFILE"' EXIT
render | channel | pace | "$MACUCO" --stdin --tx-file "$TXFILE"
