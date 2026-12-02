#!/usr/bin/env bash
# Where is Mesa's Dzn driver in the pinned 25.0.7 tree, and what is it called in meson?
#
# The configure step refused `-Dvulkan-drivers=dzn` with a list that did not include it, and
# `src/vulkan/` has no `dzn` directory. Two possibilities, and they need different answers:
# the driver moved somewhere else in the tree, or it is not in this Mesa release at all.
# This finds out rather than guessing which.
set -u
SRC=/srv/nvbridge/mesa-mesa-25.0.7

echo "=== any path named dzn ==="
find "$SRC" -maxdepth 4 -iname '*dzn*' 2>/dev/null | head -20

echo
echo "=== vulkan-drivers allowed choices (raw) ==="
grep -n -A12 "'vulkan-drivers'" "$SRC/meson_options.txt" | head -26

echo
echo "=== where is the d3d12 backend in this tree ==="
find "$SRC/src" -maxdepth 2 -iname '*d3d12*' -o -maxdepth 2 -iname '*microsoft*' 2>/dev/null | head -10

echo
echo "=== does any meson file mention dzn ==="
grep -rl "dzn" "$SRC" --include='meson.build' --include='meson_options.txt' 2>/dev/null | head -10

echo
echo "=== newest tag available upstream ==="
curl -sS --max-time 25 "https://gitlab.freedesktop.org/api/v4/projects/176/repository/tags?per_page=8" \
  2>/dev/null | grep -o '"name":"[^"]*"' | head -8
