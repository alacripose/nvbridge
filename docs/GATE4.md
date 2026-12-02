# Gate 4 — Deadlock: blocked by the driver's API level

**Not run, and not runnable on this driver.** The block is measured, and it is a fact about Dzn, not
about Deadlock.

## What Deadlock's renderer references

`rendersystemvulkan.dll` (Windows PE, x86-64, 6,266,008 bytes) references 20 recognisable Vulkan
entry points. The ones that matter for this gate:

| group | entry points found |
|---|---|
| core | `vkCreateInstance`, `vkCreateDevice`, `vkCreateShaderModule` |
| 1.1 struct chain | `vkGetPhysicalDeviceFeatures2`, `vkGetPhysicalDeviceProperties2`, `vkGetPhysicalDeviceMemoryProperties2`, `vkGetPhysicalDeviceQueueFamilyProperties2` |
| 1.2 | `vkGetSemaphoreCounterValue`, `vkWaitSemaphores`, `vkGetBufferDeviceAddress`, `vkCmdDrawIndirectCount`, `vkCreateDescriptorUpdateTemplate` |
| **1.3** | `vkQueueSubmit2`, `vkCmdPipelineBarrier2`, `vkCmdBeginRendering`, `vkGetPhysicalDeviceToolProperties` |
| **ray tracing** | `vkCreateRayTracingPipelinesKHR`, `vkCmdTraceRaysKHR`, `vkGetAccelerationStructureBuildSizesKHR` |

## What Dzn provides

```
deviceName    : Microsoft Direct3D12 (NVIDIA GeForce RTX 2070 SUPER)
apiVersion    : 1.2.305
deviceType    : 2 (DISCRETE_GPU)
vendorID      : 0x10de
```

| requirement | Dzn |
|---|---|
| Vulkan 1.2 features (timeline, BDA, drawIndirectCount) | **provided** |
| `VK_KHR_dynamic_rendering` extension name | **present** |
| `VK_KHR_synchronization2` extension name | **present** |
| `dynamicRendering` / `synchronization2` *features* | **YES** |
| `apiVersion >= 1.3` | **no** (1.2.305) |
| `vkCmdBeginRendering` symbol | **ABSENT** |
| `vkQueueSubmit2` symbol | **ABSENT** |
| `vkCmdPipelineBarrier2` symbol | **ABSENT** |
| `VK_KHR_ray_tracing_pipeline` | **absent** |
| `VK_KHR_acceleration_structure` | **absent** |
| `vkCreateRayTracingPipelinesKHR` symbol | **ABSENT** |

## Why the verdict is "blocked" and not "failed at runtime"

The capability is there and **unreachable**. `dynamicRendering: YES` says the hardware path exists;
`vkCmdBeginRendering: ABSENT` says the driver does not export the entry point, because Vulkan only
promises core-1.3 symbols when `apiVersion >= 1.3`, which Dzn does not claim.

Two wrong reports were available and both were avoided:

- checking only the feature flags → "Vulkan 1.3 supported", which is false;
- checking only `apiVersion` → misses that the capability exists and is merely gated.

Ray tracing has no such nuance: the extensions are not exposed, which is consistent with Dzn
targeting D3D12 without DXR.

## The architectural point, which gate 4 also settles

`rendersystemvulkan.dll` is a **Windows PE** loaded by `deadlock.exe` through Windows' `vulkan-1.dll`.
Dzn is a **Linux `.so`** loaded by the Linux Vulkan loader inside WSL. **A Linux ICD cannot serve a
Windows process.** So gate 4 could never have meant "`deadlock.exe` loads the WSL driver".

The routes that could connect them, and their state:

1. **Wine/Proton inside WSL** — Wine is the Win32 host, Dzn the Vulkan driver below. Even here the
   answer is the same, because Wine translates Vulkan calls to Vulkan and Dzn is still 1.2: the game
   would hit the same missing entry points.
2. **A Windows-side Vulkan ICD** — not what this project built. That is the vendor driver, and it
   already runs the game.
3. **Raising Dzn to claim 1.3** — a driver change, not an experiment. Whether Dzn's D3D12 backend
   can satisfy 1.3 semantics (dynamic rendering in particular) is a real question for that project,
   not something this one answers by asserting it.

## What this means for the project

Gates 1–3 held: a Linux Vulkan renderer built from Mesa source in WSL2, enumerating the physical RTX
2070 SUPER through D3D12, and presenting 17 frames on a real XCB swapchain. Gate 4 is blocked by an
API-level gap that is now specified rather than guessed.

That is the experiment's result. It is not "Deadlock runs on a Linux renderer", and the difference
is three missing symbols and a version field.
