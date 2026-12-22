#!/usr/bin/env bash
# runtime/vk9/vk_spv.c's shader model 2 compiler on hand-written bytecode: builds sm2_test with the standalone
# runtime.h here (-Werror), runs it, and checks every SPIR-V module it writes with spirv-val.
# Then shader model 1 (sm1_same.c) through this compiler and v0.2.65's (git show, before model 2): the words
# must be the same. Prints "vk9 sm2: ok (N modules)" and exits 0, or what failed and exits 1. Output goes to build/vk9_sm2.
set -eu
cd "$(dirname "$0")/../../.."
B=build/vk9_sm2
rm -rf "$B" && mkdir -p "$B/out"
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Itests/vk9/sm2 -Iruntime/vk9 runtime/vk9/vk_spv.c \
    tests/vk9/sm2/sm2_test.c -o "$B/sm2_test" -lm
(cd "$B/out" && ../sm2_test > ../test.log 2>&1) || { tail -20 "$B/test.log"; echo "vk9 sm2: the test failed"; exit 1; }
ok=0; bad=0
for f in "$B"/out/*.spv; do
    if "${SPIRV_VAL:-spirv-val}" --target-env vulkan1.3 "$f" > /dev/null 2> "$B/val.txt"; then ok=$((ok + 1)); else bad=$((bad + 1)); echo "spirv-val failed: $f"; head -5 "$B/val.txt"; fi
done
[ "$ok" -gt 0 ] && [ "$bad" = 0 ] || { echo "vk9 sm2: $bad of $((ok + bad)) modules failed spirv-val"; exit 1; }
# model 1 as before model 2
git show v0.2.65:runtime/vk9/vk_spv.c > "$B/vk_spv_old.c" || { echo "vk9 sm2: no v0.2.65 tag here (git fetch --tags)"; exit 1; }
mkdir -p "$B/old" "$B/new"
for v in old new; do
    src=runtime/vk9/vk_spv.c; [ $v = old ] && src="$B/vk_spv_old.c"
    gcc -std=gnu11 -O2 -Wall -Wextra -pthread -Itests/vk9/sm2 -Iruntime/vk9 "$src" tests/vk9/sm2/sm1_same.c \
        -o "$B/sm1_$v" -lm
    (cd "$B/$v" && ../sm1_$v 2> ../sm1_$v.log) || { echo "vk9 sm2: sm1_$v failed"; exit 1; }
done
same=0
for n in vs_light vs_plain ps_11 ps_12 ps_13; do
    [ -s "$B/old/$n.words" ] && [ -s "$B/new/$n.words" ] || { echo "vk9 sm2: $n.words missing"; bad=$((bad + 1)); continue; }
    if cmp -s "$B/old/$n.words" "$B/new/$n.words"; then same=$((same + 1)); else echo "shader model 1 changed: $n"; bad=$((bad + 1)); fi
done
# (the logs' refusals compared; their other lines carry compile times)
grep refused "$B/sm1_old.log" > "$B/sm1_old.refused" || true
grep refused "$B/sm1_new.log" > "$B/sm1_new.refused" || true
cmp -s "$B/sm1_old.refused" "$B/sm1_new.refused" || { echo "refusals differ:"; cat "$B"/sm1_*.refused; bad=$((bad + 1)); }
[ "$same" -gt 0 ] && [ "$bad" = 0 ] || { echo "vk9 sm2: shader model 1 output changed"; exit 1; }
echo "vk9 sm2: ok ($ok modules; shader model 1 the same as v0.2.65 in $same programs$( [ -s "$B/sm1_new.refused" ] && echo ", refused alike: $(tr '\n' ' ' < "$B/sm1_new.refused")"))"
