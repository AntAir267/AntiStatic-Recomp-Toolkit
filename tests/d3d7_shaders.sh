#!/usr/bin/env bash
# Compiles every shader of the Direct3D 7 renderer, in all its versions (draw.frag's defines: its header), and says which
# differ from the .spv.h files kept in the repository. OUT= keeps the new ones there. Byte for byte only with
# the glslang that made them (16.2.0): another version numbers things its own way.
set -u
cd "$(dirname "$0")/../runtime/d3d7/shaders" || exit 99
O=${OUT:-../../../build/d3d7_shaders}; case $O in /*) ;; *) [ -n "${OUT:-}" ] && O=../../../$O;; esac
mkdir -p "$O"; rm -f "$O/bad"; glslangValidator --version | head -1
one() {
    local n=$1 src; shift
    src=$(echo "$n" | cut -d. -f1,2)
    local v=spv_$(echo "$n" | tr . _)
    glslangValidator --target-env vulkan1.3 "$@" --vn "$v" -o "$O/$n.spv.h" "$src" > "$O/$n.log" 2>&1 || { echo "$n: does not compile"; cat "$O/$n.log"; touch "$O/bad"; return; }
    if cmp -s <(tail -n +2 "$O/$n.spv.h") <(tail -n +2 "$n.spv.h"); then   # (line 1: the compiler's version)
         echo "$n: as kept"; else echo "$n: DIFFERS"; touch "$O/bad"; fi
}
one draw.frag & one draw.frag.motion -DMOTION & one draw.frag.rays -DLIGHT_RAYS &
one draw.frag.shadow -DSHADOW_OUTPUTS & one draw.frag.shadow.motion -DSHADOW_OUTPUTS -DMOTION &
one draw.frag.refl -DRT_REFLECT & one draw.frag.refl.motion -DRT_REFLECT -DMOTION & wait
for n in *.spv.h; do
    n=${n%.spv.h}
    case $n in draw.frag*) ;; *.motion) one "$n" -DMOTION & ;; *) one "$n" & ;; esac
done
wait
[ ! -e "$O/bad" ] && echo "d3d7 shaders: ok"
