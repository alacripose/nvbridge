# Architecture: three routes to a Linux Vulkan renderer on this machine

The goal is a Linux/Debian Vulkan renderer that renders Deadlock on Windows. "On Windows" and
"Linux renderer" pull in opposite directions, so the honest move is to name the possible routes and
measure which are open, rather than assume one.

## Route A — nvdriver on a real Linux install (not available here)

`nvdriver` is the Linux kernel driver for the GPU. On bare-metal Linux it binds the card and provides
`nvidia-drm`, and a Linux Vulkan ICD from the NVIDIA userspace stack renders on it. That is the
route nvdriver exists for, and it does not run in this environment: WSL2's kernel is Microsoft's,
with no PCI access to the host GPU, so `nvidia_rs.ko` has nothing to bind. **Measured:** the probed
kernel is `6.18.33.2-microsoft-standard-WSL2` and `systemd-detect-virt` answers `wsl`.

This route is where nvdriver's value actually goes: its documentation of the hardware, its
`CONFIG_MODVERSIONS` bridge technique and its GSP-RM framing are the knowledge base. It is not a
module this experiment loads.

## Route B — Mesa Dzn (Vulkan-on-D3D12) inside WSL2 — **the route being built**

WSL2 exposes the host GPU as a paravirtual D3D12 device (`/dev/dxg` + `libd3d12.so`). Mesa's Dzn
driver translates Vulkan calls into D3D12 ones, so a Vulkan renderer built from Linux sources can
drive the real NVIDIA GPU through Microsoft's translation layer.

What this requires, and what is measured about it:

| requirement | state |
|---|---|
| `/dev/dxg` present | **present** |
| `libd3d12.so`, `libdxcore.so` | **present** |
| DirectX-Headers (build dependency) | available: candidate `1.614.1-1` |
| `libvulkan_dzn.so` | **absent** — must be built |
| Mesa version | `25.0.7-2+deb13u1`, builds `lavapipe` but not Dzn |
| Vulkan loader | present; `ldconfig` resolves `libvulkan_virtio.so` |
| A display for presentation | `/mnt/wslg/.X11-unix/X0`, `DISPLAY=:0` |

That last row is the one that decides whether this is a renderer or a compute path: **WSLg presents
an X display**, so a Vulkan swapchain has somewhere to go. Whether Dzn can back that swapchain on
this GPU is the open question the build answers.

## Route C — drive Deadlock's own Vulkan renderer from Linux (rejected as written)

Deadlock ships `rendersystemvulkan.dll` and `shaders_vulkan*.vpk`. A tempting reading is "the game
already speaks Vulkan, so point Linux Vulkan at it". It does not follow: `rendersystemvulkan.dll` is
a **Windows PE** loaded by `deadlock.exe` through the Windows Vulkan loader. A Linux Mesa driver
cannot be injected into that process, and no Linux `.so` can satisfy a Windows `LoadLibrary`. The game
would have to be re-linked, which is not this project.

What that file *does* give the project is a consumer: it fixes the Vulkan feature set and shader
compilation the renderer must satisfy, which is a much better target than a synthetic triangle.

## What is being built, concretely

1. Build Mesa with `-Dvulkan-drivers=dzn` inside the Debian WSL distro, against DirectX-Headers
   (`docs/BUILD.md`).
2. Install the resulting ICD and confirm the loader enumerates a **physical** device — not
   `lavapipe`, whose presence would otherwise make a Vulkan test pass while proving nothing about
   the GPU.
3. Present a swapchain through WSLg's X display, and record what Dzn reports about the adapter.
4. Only then attempt Deadlock: the game's Vulkan feature requirements are the acceptance target.

Step 2 is the project's real gate. A `vulkaninfo` that lists `llvmpipe` is a **failure** dressed as
a success, and this project treats it as one.
