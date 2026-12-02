#!/usr/bin/env bash
# Gate 1, step 2: install what Mesa's configure asks for, then configure Dzn.
#
# The first configure accepted `-Dvulkan-drivers=microsoft-experimental` (the real option name for
# the driver that lives in src/microsoft/vulkan) and then failed on a missing libdrm. This installs
# the remaining build dependencies and re-runs configure, printing only the dependency and error
# lines so the next missing thing is visible rather than buried in a thousand-line log.
set -u
SRC=/srv/nvbridge/mesa-mesa-25.0.7
LOG=/tmp/nvbridge-configure.log

echo "=== install remaining deps ==="
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
    libdrm-dev libudev-dev libsensors-dev libxml2-dev libelf-dev libclc-17-dev \
    > /tmp/nvbridge-apt.log 2>&1
echo "apt exit: $?"
tail -2 /tmp/nvbridge-apt.log

echo
echo "=== configure ==="
sudo rm -rf "$SRC/build"
cd "$SRC" || exit 2
sudo meson setup build --buildtype=release \
    -Dvulkan-drivers=microsoft-experimental \
    -Dgallium-drivers= -Dglx=disabled -Dplatforms=x11 \
    -Dvulkan-beta=true -Dbuild-tests=false > "$LOG" 2>&1
CFG=$?
echo "configure exit: $CFG"

echo
echo "=== missing dependencies / errors ==="
grep -E 'ERROR|Dependency .* (not found|NO)' "$LOG" | tail -12

echo
echo "=== did the microsoft backend get planned? ==="
if [ -f "$SRC/build/build.ninja" ]; then
  grep -c 'microsoft' "$SRC/build/build.ninja" 2>/dev/null | sed 's/^/microsoft refs in build.ninja: /'
  grep -o 'libvulkan[a-z_]*\.so' "$SRC/build/build.ninja" 2>/dev/null | sort -u | head
else
  echo "no build.ninja"
fi
