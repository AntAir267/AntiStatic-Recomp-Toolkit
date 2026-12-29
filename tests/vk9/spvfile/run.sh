#!/usr/bin/env bash
# runtime/vk9/vk_spv.c's saved shaders (vk_spirv.bin): added at the end, not rewritten each time; a file cut
# short or garbled is noticed and made whole; of two copies running, one writes. Output in build/vk9_spvfile.
set -u
cd "$(dirname "$0")/../../.."
B=$PWD/build/vk9_spvfile; rm -rf "$B"; mkdir -p "$B/u"
gcc -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -Itests/vk9/spvfile -Iruntime/vk9 tests/vk9/spvfile/spvfile.c -o "$B/t" -lm || exit 1
F=$B/u/vk_spirv.bin; bad=0
is() { if [ "$2" = "$3" ]; then printf '%-66s ok\n' "$1"; else printf '%-66s WRONG (%s, want %s)\n' "$1" "$2" "$3"; bad=$((bad + 1)); fi; }
t() { "$B/t" "$B/u" "$@" 2>> "$B/log"; }
is "a first run" "$(t 50)" "read 0 compiled 50"
ino=$(stat -c %i "$F"); size=$(stat -c %s "$F")
mkdir "$B/v"; "$B/t" "$B/v" 60 > /dev/null 2>&1
is "ten new ones" "$(t 60)" "read 50 compiled 10"
is "... added to the same file" "$(stat -c %i "$F")" "$ino"
is "... now the same as one made in one run" "$(cmp "$F" "$B/v/vk_spirv.bin" && echo same)" same
is "nothing new" "$(t 60)" "read 60 compiled 0"
head -c 37 /dev/urandom >> "$F"
is "a record cut short past the count is not read" "$(t 61)" "read 60 compiled 1"
is "... and is written over" "$(t 61)" "read 61 compiled 0"
truncate -s -10 "$F"
is "the file cut short: the last one made again" "$(t 61)" "read 60 compiled 1"
is "... and the file whole again" "$(t 61)" "read 61 compiled 0"
printf '\377\377\377\377' | dd of="$F" bs=1 seek=$((size / 2)) conv=notrunc 2> /dev/null
r=$(t 61); is "garbled in the middle: fewer read" "$([ "${r#read }" != "$r" ] && [ "$(echo "$r" | cut -d' ' -f2)" -lt 61 ] && echo yes)" yes
is "... and the file whole again" "$(t 61)" "read 61 compiled 0"
mkfifo "$B/f"; "$B/t" "$B/u" 61 hold < "$B/f" > "$B/a.txt" 2>> "$B/log" & exec 9> "$B/f"
for _ in $(seq 50); do [ -s "$B/a.txt" ] && break; sleep 0.1; done
sum=$(sha256sum < "$F")
is "a second copy beside the first reads and compiles" "$(t 80)" "read 61 compiled 19"
is "... and leaves the file alone" "$(sha256sum < "$F")" "$sum"
exec 9>&-; wait
is "the first gone, the next one writes" "$(t 80)" "read 61 compiled 19"
is "... for good" "$(t 80)" "read 80 compiled 0"
w=0
for _ in $(seq 20); do rm -f "$F"; t 200 > /dev/null & t 200 > /dev/null & wait; [ "$(t 200)" = "read 200 compiled 0" ] || w=$((w + 1)); done
is "two copies started together, 20 times: the next reads all" "$w" 0
[ $bad = 0 ] && echo "vk9 saved shaders: ok" || { echo "vk9 saved shaders: $bad wrong"; exit 1; }
