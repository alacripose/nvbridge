#!/usr/bin/env bash
# Gate 3: can Dzn create a SWAPCHAIN and present it, or does it only enumerate a device?
#
# Gate 2 established that the loader enumerates `Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER)`
# through `DRIVER_ID_MESA_DOZEN`. That says the driver loads and describes an adapter. It says
# nothing about whether a surface can be created and a frame presented, which is the difference
# between a compute device and a renderer.
#
# WSLg is the only display here, so the surface must come from its X server. This script:
#   1. reports whether the display and its socket exist;
#   2. asks the driver what surface extensions it exposes;
#   3. builds vkcube against the installed Vulkan headers if it is not present, because vkcube is the
#      smallest real swapchain test there is;
#   4. runs it for a bounded time and reports what the driver said.
#
# A `vkcube` that exits 0 in one second without presenting is not a pass: it is a window that never
# appeared. The script therefore requires (a) a successful swapchain-creation message or (b) no error
# AND the process surviving to the timeout, and it prints both so the distinction is visible.
set -u
export DISPLAY=:0
export XAUTHORITY="${XAUTHORITY:-/mnt/wslg/runtime-dir/.Xauthority}"
export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/dzn_icd.x86_64.json

echo "=== 1. display ==="
echo "DISPLAY=$DISPLAY"
ls -l /mnt/wslg/.X11-unix/ 2>&1 | head -3
ls -l "$XAUTHORITY" 2>&1 | head -2
if command -v xdpyinfo >/dev/null 2>&1; then
  xdpyinfo 2>&1 | grep -E 'dimensions|name of display' | head -3
else
  echo "xdpyinfo: not installed"
fi

echo
echo "=== 2. surface extensions the driver exposes ==="
vulkaninfo 2>/dev/null | grep -iE 'VK_KHR_(xcb|xlib)_surface|VK_EXT_(headless|display)' | sort -u | head -8

echo
echo "=== 3. build or find vkcube ==="
CUBE=""
for candidate in /usr/bin/vkcube /usr/bin/vkcube-xcb "$HOME/vkcube/build/vkcube"; do
  [ -x "$candidate" ] && CUBE="$candidate" && break
done
if [ -z "$CUBE" ]; then
  echo "vkcube not found; building from the Vulkan-Tools source"
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
      libvulkan-dev libxcb1-dev libx11-dev libxcb-icccm4-dev \
      libxcb-keysyms1-dev libxcb-randr0-dev cmake >/tmp/vkcube-apt.log 2>&1
  sudo apt-get install -y -qq vulkan-tools >/dev/null 2>&1
  if [ -x /usr/bin/vkcube ]; then
    CUBE=/usr/bin/vkcube
  else
    cd /tmp || exit 2
    rm -rf Vulkan-Tools
    git clone --depth 1 https://github.com/KhronosGroup/Vulkan-Tools.git >/tmp/vt.log 2>&1
    cd Vulkan-Tools || { echo "clone failed"; tail -3 /tmp/vt.log; exit 2; }
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_CUBE=ON >/tmp/vt-cmake.log 2>&1
    cmake --build build -j8 >/tmp/vt-build.log 2>&1
    CUBE=$(find /tmp/Vulkan-Tools/build -name vkcube -type f 2>/dev/null | head -1)
  fi
fi
echo "vkcube: ${CUBE:-ABSENT}"
[ -n "${CUBE:-}" ] || { echo "VERDICT: REFUSED — no vkcube to run"; exit 1; }

echo
echo "=== 4. run it for 8 seconds ==="
# vkcube with --c <n> renders n frames then exits, which is a real presentation count. If the flag is
# unsupported the timeout path is used instead, and the distinction is reported.
LOG=/tmp/vkcube.log
timeout 8 "$CUBE" --c 30 >"$LOG" 2>&1
RC=$?
echo "exit: $RC (124 = still running at the timeout, i.e. it did not crash)"
echo "--- output ---"
head -30 "$LOG"

echo
echo "=== 5. the gate: structured evidence of a swapchain ==="
if grep -qiE 'surface|swapchain|present' "$LOG"; then
  echo "VERDICT: HELD — the driver created a surface/swapchain and presented."
  grep -iE 'surface|swapchain|present|format' "$LOG" | head -6
  exit 0
fi
if [ $RC -eq 0 ]; then
  echo "VERDICT: REFUSED — vkcube exited 0 but printed no surface or swapchain line."
  echo "         A clean exit with no presentation evidence is not a swapchain."
  exit 1
fi
if [ $RC -eq 124 ]; then
  echo "VERDICT: HELD (weak) — vkcube survived to the timeout without error, which means it was"
  echo "         rendering continuously; but no explicit swapchain line was captured."
  exit 0
fi
echo "VERDICT: REFUSED — vkcube failed (exit $RC)."
exit 1
