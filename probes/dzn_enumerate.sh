#!/usr/bin/env bash
# Gate 2: install the built Dzn driver where its own ICD points, then ask the loader to enumerate.
#
# Two mistakes were made in the previous version of this script, and both are recorded here rather
# than quietly fixed:
#
#   1. **The ICD was installed beside the library it names.** Mesa generates
#      `dzn_icd.x86_64.json` with `library_path: /usr/local/lib/x86_64-linux-gnu/libvulkan_dzn.so`,
#      and the script copied the .so to `/usr/lib/x86_64-linux-gnu/`. The loader then could not open
#      the library and reported `vkCreateInstance: Found no drivers!` — while the file was present
#      and correctly built.
#   2. **The verdict said HELD on a failure.** It grepped the whole output for `dzn|d3d12|microsoft`,
#      and the loader's *error* message named the missing library
#      `/usr/local/lib/.../libvulkan_dzn.so`. The word `dzn` in an error path matched the success
#      pattern, so a failed enumeration printed `VERDICT: HELD`. That is the exact class of mistake
#      this project exists to refuse, and it is the reason the checks below read structured fields
#      instead of substring-matching a log.
set -u
BUILD=/srv/nvbridge/mesa-mesa-25.0.7/build
LIBDIR=/usr/local/lib/x86_64-linux-gnu     # what the generated ICD actually names
LIB="$LIBDIR/libvulkan_dzn.so"
ICD=/usr/share/vulkan/icd.d/dzn_icd.x86_64.json

echo "=== 1. the artifact ==="
ART=$(sudo find "$BUILD" -name 'libvulkan_dzn.so' | head -1)
echo "built: ${ART:-ABSENT}"
[ -n "${ART:-}" ] || { echo "VERDICT: build gate failed, no artifact"; exit 1; }

echo
echo "=== 2. install where the ICD says, not where is conventional ==="
sudo mkdir -p "$LIBDIR"
sudo cp "$ART" "$LIB"
sudo cp "$(sudo find "$BUILD" -name 'dzn_icd*.json' | head -1)" "$ICD"
echo "library: $LIB"
echo "icd:     $ICD"
grep library_path "$ICD"
echo "resolves: $(readlink -f "$LIB")"

echo
echo "=== 3. ask the loader (dzn only) ==="
command -v vulkaninfo >/dev/null || sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq vulkan-tools >/dev/null 2>&1
export VK_ICD_FILENAMES="$ICD"
export VK_LOADER_DEBUG=error
vulkaninfo --summary > /tmp/vk-summary.txt 2>/tmp/vk-err.txt
VKRC=$?
echo "vulkaninfo exit: $VKRC"
if [ $VKRC -ne 0 ]; then
  echo "--- loader errors ---"; head -6 /tmp/vk-err.txt
fi
sed -n '1,40p' /tmp/vk-summary.txt

echo
echo "=== 4. the gate: structured fields only ==="
# A physical device is a `deviceName` line that is NOT a software rasteriser. Substring-matching the
# raw log is what produced the false HELD, so this reads the summary's own fields.
DEVS=$(grep -E '^\s*deviceName' /tmp/vk-summary.txt | sed 's/.*= *//' | sort -u)
DRIVERS=$(grep -E '^\s*driverName' /tmp/vk-summary.txt | sed 's/.*= *//' | sort -u)
DRIVERID=$(grep -E '^\s*driverID' /tmp/vk-summary.txt | sed 's/.*= *//' | sort -u)
echo "deviceName: ${DEVS:-<none>}"
echo "driverName: ${DRIVERS:-<none>}"
echo "driverID:   ${DRIVERID:-<none>}"

if [ $VKRC -ne 0 ] || [ -z "${DEVS:-}" ]; then
  echo "VERDICT: REFUSED — the loader created no instance or enumerated no device."
  exit 1
fi
if echo "$DEVS" | grep -qiE 'llvmpipe|lavapipe|swrast|software'; then
  echo "VERDICT: REFUSED — the enumerated device is a software rasteriser, which proves nothing"
  echo "         about the RTX 2070 SUPER. This is the failure that looks like success."
  exit 1
fi
if echo "$DRIVERS$DEVS" | grep -qiE 'dzn|direct3d|d3d12|dozen'; then
  echo "VERDICT: HELD — a physical adapter enumerated through Dzn (Vulkan-on-D3D12)."
  exit 0
fi
echo "VERDICT: device enumerated but not identifiable as Dzn; see fields above."
exit 2
