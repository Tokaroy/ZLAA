#!/bin/bash
# tour.sh <points file> <out dir> [first [last]]: the area tour. For each point (tour_points.py --tour: level, start
# name, cell, x y z, rotation), the beach test save (testsaves/testsave2, Autosave slot) is sent there (tools/las_save.py:
# level, start "$NONE", the point's position; in all four slots, so the file select loads it wherever its cursor is),
# loaded by thor_run (LAA_SAVE_DIR=files/tour), Link walks a little, screenshots at frames 2400 and 2700. Per point:
# out/NNN_<level>.log and .png; TOUR_UNTIL=frame: run longer (default 2700; the last picture is that frame's);
# TOUR_ENV="KEY=VALUE ...": more settings for the runs (LAA_HITCH_LOG=1...);
# out/results.txt: crash, app exit, GPU hangs (dmesg), frames over 20 ms after the
# load. Report: tour_report.py out. Nothing of the player's own saves is used or touched.
. "$(dirname "$0")/env.sh"
T=$(cd "$(dirname "$0")" && pwd); points=$1; out=$2; first=${3:-1}; last=${4:-9999}
mkdir -p "$out"
U=01006bb00c6f0000/4c41415245434f4d0000000000000001_type1
base=$X/testsaves/testsave2/$U
[ -f "$base/savedata3.bin" ] || { echo "no test save in $base"; exit 1; }
SCRIPT="300:A,400:A,700:L+R,900:L+R,1100:L+R,1300:A,1500:A,1700:A,2450:SUP*40,2550:SDOWN*40"
until=${TOUR_UNTIL:-2700}
n=0
while read -r -u 3 level start cell x y z ry; do
  n=$((n + 1))
  [ $n -lt $first ] || [ $n -gt $last ] && continue
  [ -n "$($W shell pidof io.github.zlaa | tr -d '\r')" ] && { echo "ZLAA is open: stopping"; exit 1; }
  tag=$(printf "%03d_%s" $n "$level")
  rm -rf $X/transfer/tour; mkdir -p $X/transfer/tour
  for s in 0 1 2 3; do
    cp $base/savedata3.bin $X/transfer/tour/savedata$s.bin
    python3 $T/../las_save.py $X/transfer/tour/savedata$s.bin --level "$level" --start '$NONE' --pos "$x,$y,$z" --name Tour > /dev/null
  done
  cp $base/screenshot*.bin $X/transfer/tour/
  $W shell "rm -rf /sdcard/ZLAAtour; mkdir -p /sdcard/ZLAAtour $A/tour/$U; chmod 2777 $A/tour $A/tour/01006bb00c6f0000 $A/tour/$U 2>/dev/null"
  $W push "$(xa transfer/tour)/." /sdcard/ZLAAtour/ > /dev/null
  $W shell "rm -f $A/tour/$U/* $A/tour/$U.dirty 2>/dev/null; cp /sdcard/ZLAAtour/* $A/tour/$U/ && chmod 666 $A/tour/$U/*; rm -rf /sdcard/ZLAAtour"
  hangs0=$($W shell "dmesg | grep -c 'GPU hang'" | tr -d '\r')
  UNTIL=$until SHOT_EVERY=300 SCRIPT="$SCRIPT" $T/thor_run.sh "$out/$tag.log" LAA_SAVE_DIR=$A/tour LAA_GPU_TIMING_AT=0 $TOUR_ENV > "$out/$tag.run.txt" 2>&1
  hangs1=$($W shell "dmesg | grep -c 'GPU hang'" | tr -d '\r')
  for f in 002400 $(printf %06d $until); do
    $W pull $A/shots/frame_$f.png "$(xa transfer/tour_$f.png)" > /dev/null 2>&1 && cp $X/transfer/tour_$f.png "$out/$tag.$f.png"
  done
  [ $until = 2700 ] || cp "$out/$tag.$(printf %06d $until).png" "$out/$tag.002700.png" 2>/dev/null   # (the report's picture)
  crash=$(grep -c "host backtrace" "$out/$tag.log"); exited=$(grep -c "APP EXITED" "$out/$tag.run.txt")
  slow=$(grep "nvn: frames:" "$out/$tag.log" | sed -n '8,9p' | grep -o '[0-9]* over 20 ms' | awk '{s+=$1} END {print s+0}')
  echo "$tag $level $start crash=$crash exited=$exited hangs=$((hangs1 - hangs0)) slow=$slow" | tee -a "$out/results.txt"
done 3< "$points"
$W shell "rm -f $A/tour/$U/* 2>/dev/null"
