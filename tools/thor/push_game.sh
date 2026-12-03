#!/bin/bash
# push_game.sh [build dir]: strip a game library (libgame-<main build id>.so, default build/game) and push it to
# <app folder>/game/ when it changed; the app copies it to internal storage at start-up (runtime/game_lib.c)
. "$(dirname "$0")/env.sh"
set -e -o pipefail
B=${1:-$HOME/laar-build/android/build/game}
G=$(ls $B/libgame-*.so); N=$(basename $G); S=$X/game/$N
mkdir -p $X/game
# (whole seconds: the Windows drive keeps times less exactly than Linux, so "-nt" was true after every copy)
if [ ! -f $S ] || [ $(stat -c %Y $G) -gt $(stat -c %Y $S) ]; then
  STRIP=$(ls ~/laar-build/android/sdk/ndk/*/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip | head -1)
  $STRIP --strip-debug -o $S.tmp $G && touch -r $G $S.tmp
  $W shell mkdir -p $A/game
  $W push "$(xa game/$N.tmp)" $A/game/$N | tail -1
  mv $S.tmp $S                    # (only once it is on the device: a failed push is tried again next time)
fi
