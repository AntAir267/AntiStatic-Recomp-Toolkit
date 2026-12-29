#!/usr/bin/env bash
# Compiles the Direct3D 7 renderer with the stub game's port files, and checks that it links nothing of
# Vulkan (v0.2.69: an older loader lacks the newer functions). SDL3=, VK_INC= as in tests/farm_check.sh.
set -u
cd "$(dirname "$0")/.."
B=build/d3d7; mkdir -p $B; fail=0
for f in runtime/d3d7/*.c; do
    o=$B/$(basename "$f" .c).o
    gcc -std=gnu11 -O1 -fno-strict-aliasing -Itests/stubgame/port -Iruntime/win32 -Iruntime/cpu -Iruntime/rewrite -Iruntime/d3d7 \
        -I"$SDL3/include" -I"$VK_INC" -c "$f" -o "$o" 2>> $B/build.log || { echo "  $f did not compile"; fail=1; }
done
linked=$(nm -u $B/*.o 2>/dev/null | grep -oE '\bvk[A-Z][A-Za-z0-9]+$' | sort -u | tr '\n' ' ')
[ -z "$linked" ] || { echo "  links Vulkan by name: $linked"; fail=1; }
[ $fail = 0 ] && echo "d3d7 build: ok ($(ls $B/*.o | wc -l) objects, no Vulkan function linked)" || { grep -m 12 'error' $B/build.log; echo "d3d7 build: FAILED"; }
exit $fail
