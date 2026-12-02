# nvbridge

**A sibling of [`QuixiAI/nvdriver`](https://github.com/QuixiAI/nvdriver): can a Linux Vulkan renderer,
built inside WSL2, drive the physical NVIDIA GPU well enough to render Deadlock on Windows?**

Short answer, measured: **it renders, it does not run Deadlock.** Three of four gates held; the fourth
is blocked by an API-level gap that is specified rather than guessed at.

## The result

| gate | question | result |
|---|---|---|
| 1 — build | does Mesa compile the Dzn driver here | **held** — `libvulkan_dzn.so`, 9.7 MB |
| 2 — enumeration | does the loader see a physical adapter | **held** — RTX 2070 SUPER, `DRIVER_ID_MESA_DOZEN` |
| 3 — presentation | can a swapchain present frames | **held** — 4 images, 17 frames, all `VK_SUCCESS` |
| 4 — Deadlock | does the game's Vulkan path run | **blocked** — Dzn is 1.2, the renderer references 1.3 + ray tracing |

The interesting part is what held. WSL2 exposes the host GPU as a paravirtual **D3D12** device, not as
a Vulkan device: there is no NVIDIA Vulkan ICD for WSL and none is published. Mesa's **Dzn**
(Vulkan-on-D3D12) is the only route, and Debian 13 does not ship it, so it was built from source.

```
[485/485] Linking target src/microsoft/vulkan/libvulkan_dzn.so

GPU0:
    deviceName  = Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER)
    driverID    = DRIVER_ID_MESA_DOZEN
    deviceType  = PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
    vendorID    = 0x10de
    apiVersion  = 1.2.305

vkCreateSwapchainKHR  granted 4 images at 640x360
vkQueuePresentKHR     VK_SUCCESS   (17 frames, 16/16 repeats)
```

## Why gate 4 is blocked, precisely

`rendersystemvulkan.dll` references Vulkan **1.3** (`vkQueueSubmit2`, `vkCmdPipelineBarrier2`,
`vkCmdBeginRendering`) and **ray tracing** (`vkCreateRayTracingPipelinesKHR`). Dzn advertises
`apiVersion 1.2.305` and does not export those symbols.

The subtlety worth recording: `dynamicRendering` and `synchronization2` report **YES** as *features*,
while their *entry points* are **ABSENT** — because Vulkan only promises core-1.3 symbols when
`apiVersion >= 1.3`. The capability exists and is unreachable. A report checking only feature flags
would have claimed 1.3 support; one checking only the version field would have missed that the
capability is there.

There is also an architectural fact gate 4 settles regardless: `rendersystemvulkan.dll` is a **Windows
PE** loaded through Windows' `vulkan-1.dll`, while Dzn is a **Linux `.so`** loaded by the Linux loader
inside WSL. **A Linux ICD cannot serve a Windows process.** Running the game under Wine/Proton would
hit the same 1.2 ceiling, because Wine translates to Vulkan and the driver below is still 1.2.

## Why nvdriver is a sibling, not a dependency

nvdriver is a clean-room `#![no_std]` Rust **Linux kernel** driver: it builds `nvidia_rs.ko` and binds
a GPU on a PCI bus. WSL2 runs a Microsoft kernel with no PCI access to the host GPU, so it cannot bind
here. Its contribution to this project is documented hardware knowledge — GSP-RM framing,
`CONFIG_MODVERSIONS` bridging, BAR1 behaviour — not a module this loads. Claiming otherwise would be
adjacency without mechanism.

## Layout

| path | what it is |
|---|---|
| `docs/GATES.md` | the four gates, with the predictions that turned out wrong |
| `docs/GATE4.md` | the gate-4 block, specified |
| `docs/BUILD.md` | the working Dzn build, and the two steps that are easy to get wrong |
| `docs/ARCHITECTURE.md` | the routes considered and why Dzn is the one |
| `probes/dzn_swapchain.c` | gate 3: creates an XCB swapchain and presents frames |
| `probes/dzn_capability.c` | gate 4: what the driver provides vs what the renderer needs |
| `reports/` | the receipts, each with a blake3 digest |

## Reproducing it

Everything ran inside the Debian WSL distro on an RTX 2070 SUPER (driver 617.42). The build steps are
in `docs/BUILD.md`; the install path detail matters — put the library where the generated ICD says,
not where convention suggests, or the loader reports `Found no drivers!` while the driver sits there
built and correct.

## Status

Gates 1–3 held; gate 4 blocked by measurement. This is not "Deadlock runs on a Linux renderer", and
the distance between those two statements is three missing symbols and a version field.
