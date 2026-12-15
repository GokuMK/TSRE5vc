#!/usr/bin/env bash
# coach-root.sh <msts-root> <route> <coaches> <out-dir>: a game root of links
# to <msts-root> whose route also finds assets-gen's 174a-10.glb and
# 111a-20.glb (from the folder <coaches>, a packing variant) in SHAPES, so
# stills.json and moving.json can place a train of them without changing the
# route.
set -eu
src=$1; route=$2; coaches=$(realpath "$3"); out=$4
rm -rf "$out"
mkdir -p "$out/ROUTES/$route/SHAPES"
for e in "$src"/*; do n=$(basename "$e"); [ "$n" = ROUTES ] || ln -s "$e" "$out/$n"; done
for e in "$src/ROUTES/$route"/*; do n=$(basename "$e"); [ "$n" = SHAPES ] || ln -s "$e" "$out/ROUTES/$route/$n"; done
find "$(realpath "$src/ROUTES/$route/SHAPES")" -mindepth 1 -maxdepth 1 -exec ln -s -t "$out/ROUTES/$route/SHAPES" {} +
for car in 174a-10 111a-20; do ln -sf "$coaches/$car.glb" "$out/ROUTES/$route/SHAPES/$car.glb"; done
echo "$out"
