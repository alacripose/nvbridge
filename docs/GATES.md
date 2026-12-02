# nvbridge gates — three held, one not run

Every gate answered by an artifact, and the predictions that turned out wrong are kept.

| gate | what it settles | state |
|---|---|---|
| 1 — build | does Mesa compile the Dzn driver in this distro | **HELD** |
| 2 — enumeration | does the loader see a **physical** adapter through Dzn | **HELD** |
| 3 — presentation | can a swapchain be created and frames presented | **HELD** |
| 4 — Deadlock | does the game's Vulkan path run | **not run** |

Evidence: `reports/gates.json`, `reports/gate3-present.json`, `reports/dzn-build.json`.

## Gate 1 — build: HELD

```
[485/485] Linking target src/microsoft/vulkan/libvulkan_dzn.so
-rwxr-xr-x 1 root root 9727160 libvulkan_dzn.so
```

The working invocation, which is **not** the one this project first wrote down:

```sh
meson setup build --buildtype=release \
    -Dvulkan-drivers=microsoft-experimental \
    -Dgallium-drivers= -Dglx=disabled -Dplatforms=x11 \
    -Dvulkan-beta=true -Dbuild-tests=false
ninja -C build
```

Dependencies, in the order configure demanded them: `meson`, `ninja-build`,
`directx-headers-dev` (1.614.1-1), `libdrm-dev`, `libudev-dev`, `libsensors-dev`, `libxml2-dev`,
`libelf-dev`, `libxcb-randr0-dev`, `libx11-xcb-dev`, `libxcb-dri3-dev`, `libxcb-present-dev`,
`libxshmfence-dev`, `libxcb-xfixes0-dev`, `libxcb-glx0-dev`, plus LLVM 19 (`llvm-19-dev`,
`libclang-cpp19-dev`) for NIR.

## Gate 2 — enumeration: HELD

```
GPU0:
    apiVersion    = 1.2.305
    vendorID      = 0x10de
    deviceID      = 0x1e84
    deviceType    = PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
    deviceName    = Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER)
    driverID      = DRIVER_ID_MESA_DOZEN
    driverName    = Dozen
```

`vendorID 0x10de` and `PHYSICAL_DEVICE_TYPE_DISCRETE_GPU` are what distinguish this from the
`lavapipe` software rasteriser, which is installed here and would otherwise let a Vulkan test pass
while proving nothing.

## Gate 3 — presentation: HELD

`probes/dzn_swapchain.c` asks the API rather than inferring from an exit code:

```
device:            Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER), type 2 (DISCRETE_GPU)
graphics queue:    family 0
xcb window:        0x600000 mapped on a 1920x1080 screen
surface caps:      640x360, minImages 3, maxImages 0 (unbounded)
surface formats:   2, first VkFormat 50 (B8G8R8A8_UNORM), colorspace 0 (SRGB_NONLINEAR)
present modes:     4 — IMMEDIATE, MAILBOX, FIFO, FIFO_RELAXED
vkCreateSwapchainKHR  granted 4 images at 640x360
vkAcquireNextImageKHR VK_SUCCESS (image 0)
vkQueuePresentKHR     VK_SUCCESS
additional frames     16/16 presented
```

All four present modes are offered, which is worth noting: a translator that only supported FIFO
would still pass a naive test. Four images and unbounded `maxImageCount` mean the swapchain is a
real one, not a stub.

**Why not `vkcube`.** `vkcube --c 30` exited 0 and printed
`Selected GPU 0: Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER)` with `Selected WSI platform:
xcb` — strong evidence, but it never names the surface or the swapchain, so a verdict resting on its
exit code would be an inference from a process's silence. The gate is a program that prints the
`VkResult` of every call instead.

## Gate 4 — Deadlock: not run

The game ships `rendersystemvulkan.dll` and `shaders_vulkan*.vpk`, so its Vulkan path exists. Whether
Dzn satisfies what that DLL requires is a separate measurement with its own feature set, extension
list and limits, and it is **not** inferred from gates 1–3. A driver that presents a cube is not a
driver that runs a Source 2 title.

## Predictions that were wrong, kept rather than deleted

| claim, written before the build | what happened |
|---|---|
| `-Dvulkan-drivers=dzn` | **wrong.** Mesa 25.0.7 lists `microsoft-experimental`; the driver lives at `src/microsoft/vulkan/`, not `src/vulkan/dzn/`. Meson refused the value by name. |
| Expected failure #1: "Dzn may refuse the WSL adapter" | **did not happen.** Enumerated as a discrete physical device and presented 17 frames. |
| Expected failure #2: "WSLg's X server may not accept a D3D12-backed swapchain" | **did not happen.** XCB swapchain, 4 images, all four present modes. |
| Expected failure #3: "Deadlock's feature requirements may exceed what Dzn implements" | **still open.** Gate 4. |

## Three mistakes in the instruments, all recorded

The driver worked on the first honest attempt. Three of the failures along the way were mine:

1. **`probes/dzn_enumerate.sh` printed `VERDICT: HELD` on a failed enumeration.** It installed the
   library to `/usr/lib/x86_64-linux-gnu/` while the generated ICD named
   `/usr/local/lib/x86_64-linux-gnu/`, so the loader said `Found no drivers!` — and the verdict grep
   matched the word `dzn` in the **error path**. Fixed by installing where the ICD points and reading
   structured fields.
2. **`vkcube` was accepted as gate 3 evidence.** It is a process exit code, not a swapchain result.
   Replaced by `dzn_swapchain.c`.
3. **The gate-3 probe built from a mangled path.** A stray `replace()` in the `.c` path made gcc
   report "no such file", so the gate read REFUSED for a source that compiles cleanly by hand.
   Fixed by building the mount path once.
