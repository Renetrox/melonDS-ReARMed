#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
echo "$out"
export MELONDS_TEST_ROM="${1:?ROM}" MELONDS_TEST_FAST_MEMORY=1 MELONDS_TEST_CYCLES=1 MELONDS_TEST_3D_MODE=disabled MELONDS_TEST_CACHE=1 MELONDS_TEST_LIMIT=5 TZ=UTC
unset MELONDS_TEST_ORIGINAL MELONDS_TRACE_LINES
gcc -O2 -rdynamic -DAUDIO_BENCH -DMELONDS_TEST_EPOCH=1700000000 -DFRAMES="${FRAMES:-240}" -Isrc/libretro/libretro-common/include tools/frameskip-test/smoke.c -ldl -o "$out/test"
make -j2
for v in opt base; do
  mkdir "$out/$v"
  cp -a src Makefile* "$out/$v/"
  if [ "$v" = base ]; then
    git diff -U0 5c2f912 55f5679 -- src/SPU.cpp src/libretro/libretro.cpp | patch -d "$out/base" -p1 --batch
  fi
  for kind in plain profile; do
    flag=
    if [ "$kind" = profile ]; then flag=-DMELONDS_AUDIO_PROFILE; fi
    GIT_DIR="$PWD/.git" make -s -C "$out/$v" -j2 -W src/SPU.cpp -W src/libretro/libretro.cpp INCFLAGS_PLATFORM="$flag"
    mv "$out/$v/melonds_rearmed_libretro.so" "$out/$v/$kind.so"
  done
done
export AUDIO_STATE="$out/start.state"
unset AUDIO_PREPARE
mkdir "$out/warmup"
AUDIO_PREPARE=1 "$out/test" "$out/base/plain.so" "$out/warmup" disabled 1 0 0 1 0 1 >"$out/warmup.log" 2>&1
i=0
for mode in plain plain plain 0 1 2 0 0; do
  order="base opt"
  if [ $((i%4)) = 2 ]; then order="opt base"; fi
  kind=profile
  if [ "$mode" = plain ]; then kind=plain; fi
  for v in $order; do
    i=$((i+1))
    mkdir "$out/sys$i"
    MELONDS_AUDIO_PROFILE="$mode" "$out/test" "$out/$v/$kind.so" "$out/sys$i" disabled 1 0 0 1 0 1 > "$out/$i.out" 2>"$out/$i.err"
    grep '^cycle ' "$out/$i.out" > "$out/$i.frames"
    test "$(wc -l < "$out/$i.frames")" = "${FRAMES:-240}"
    cmp "$out/1.frames" "$out/$i.frames"
    grep -Eq "^cycle 0 frame [0-9]+ [1-9][0-9]* [0-9a-f]*[1-9a-f][0-9a-f]* " "$out/$i.frames" || { echo "Sin audio activo" >&2; exit 1; }
    echo "$i $v $mode" | tee -a "$out/runs"
    grep -E "^(cpu_ns|audio_ns)" "$out/$i.err"
  done
done
python3 tools/audio-test/summary.py "$out"
