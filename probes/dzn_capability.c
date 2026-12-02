/* Gate 4, step 2: does Dzn actually provide what Deadlock's renderer references?
 *
 * `deadlock_vulkan_imports.py` measured that `rendersystemvulkan.dll` references Vulkan 1.3 entry
 * points (`vkQueueSubmit2`, `vkCmdPipelineBarrier2`, `vkGetPhysicalDeviceToolProperties`), Vulkan 1.2
 * features (timeline semaphores, buffer device address), and ray tracing
 * (`vkCreateRayTracingPipelinesKHR`, acceleration structures). Dzn reported `apiVersion 1.2.305`.
 *
 * A referenced symbol is not a hard requirement — a renderer can probe and fall back. So this asks
 * the driver directly, through the API, instead of inferring from a string scan:
 *
 *   - what `apiVersion` and `driverVersion` the device advertises;
 *   - whether the Vulkan 1.2 features the DLL names are enabled;
 *   - whether `VK_KHR_ray_tracing_pipeline` / `VK_KHR_acceleration_structure` are exposed at all;
 *   - whether the 1.3 entry points resolve (`dlsym` on the ICD), which is a harder fact than a
 *     version number.
 *
 * That produces the actual gate-4 verdict: not "we tried and it failed", but "the target requires X
 * and the driver provides Y", with the difference named.
 *
 * Build: gcc -O1 -o dzn_capability dzn_capability.c -lvulkan -ldl
 */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VK_USE_PLATFORM_XCB_KHR 1
#define VK_ENABLE_BETA_EXTENSIONS 1
#include <vulkan/vulkan.h>

int main(void) {
  VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                           .pApplicationName = "nvbridge-gate4",
                           .apiVersion = VK_API_VERSION_1_2};
  /* Ask only for 1.2: if the loader is told 1.3 the driver may refuse the instance, and this probe
   * wants the device's own advertised version, not a negotiation result. */
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &app};
  VkInstance inst;
  if (vkCreateInstance(&ici, NULL, &inst) != VK_SUCCESS) {
    printf("FAIL vkCreateInstance\n");
    return 1;
  }
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(inst, &n, NULL);
  if (n == 0) { printf("FAIL no devices\n"); return 1; }
  VkPhysicalDevice *devs = calloc(n, sizeof(*devs));
  vkEnumeratePhysicalDevices(inst, &n, devs);
  VkPhysicalDevice phys = devs[0];

  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(phys, &p);
  printf("=== 1. what the driver advertises ===\n");
  printf("deviceName      : %s\n", p.deviceName);
  printf("apiVersion      : %u.%u.%u\n", VK_VERSION_MAJOR(p.apiVersion),
         VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion));
  printf("driverVersion   : %u.%u.%u (vendor-encoded)\n",
         VK_VERSION_MAJOR(p.driverVersion), VK_VERSION_MINOR(p.driverVersion),
         VK_VERSION_PATCH(p.driverVersion));
  printf("deviceType      : %d (2 = DISCRETE_GPU)\n", p.deviceType);
  printf("vendorID        : 0x%x\n", p.vendorID);

  printf("\n=== 2. the Vulkan 1.2 features Deadlock's renderer names ===\n");
  VkPhysicalDeviceVulkan12Features f12 = {.sType =
                                              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                  .pNext = &f12};
  vkGetPhysicalDeviceFeatures2(phys, &f2);
  int tl = f12.timelineSemaphore;
  int bda = f12.bufferDeviceAddress;
  int dic = f12.drawIndirectCount;
  printf("timelineSemaphore      : %s\n", tl ? "YES" : "no");
  printf("bufferDeviceAddress    : %s\n", bda ? "YES" : "no");
  printf("drawIndirectCount      : %s\n", dic ? "YES" : "no");

  printf("\n=== 3. the Vulkan 1.3 features the renderer references ===\n");
  int has13 = p.apiVersion >= VK_API_VERSION_1_3;
  printf("apiVersion >= 1.3      : %s%s\n", has13 ? "YES" : "no",
         has13 ? "" : "   <-- dynamic rendering / sync2 unavailable at this version");
  /* Ask for the 1.3 struct anyway: a driver can expose the extension without raising apiVersion. */
  VkPhysicalDeviceVulkan13Features f13 = {.sType =
                                              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  VkPhysicalDeviceFeatures2 f3 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                  .pNext = &f13};
  vkGetPhysicalDeviceFeatures2(phys, &f3);
  printf("dynamicRendering       : %s\n", f13.dynamicRendering ? "YES" : "no");
  printf("synchronization2       : %s\n", f13.synchronization2 ? "YES" : "no");

  printf("\n=== 4. device extensions Dzn exposes ===\n");
  uint32_t ec = 0;
  vkEnumerateDeviceExtensionProperties(phys, NULL, &ec, NULL);
  VkExtensionProperties *exts = calloc(ec ? ec : 1, sizeof(*exts));
  vkEnumerateDeviceExtensionProperties(phys, NULL, &ec, exts);
  printf("count: %u\n", ec);
  const char *want[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME,
                        VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME,
                        VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                        "VK_KHR_synchronization2",
                        "VK_KHR_dynamic_rendering",
                        "VK_KHR_timeline_semaphore",
                        "VK_KHR_buffer_device_address"};
  for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
    int found = 0;
    for (uint32_t j = 0; j < ec; j++)
      if (strcmp(exts[j].extensionName, want[i]) == 0) { found = 1; break; }
    printf("  %-42s %s\n", want[i], found ? "YES" : "no");
  }

  printf("\n=== 5. do the 1.3 entry points actually resolve in the ICD? ===\n");
  /* dlsym on the ICD is a harder fact than a version field: the symbol is either there or not. */
  const char *libs[] = {"/usr/local/lib/x86_64-linux-gnu/libvulkan_dzn.so",
                        "/usr/lib/x86_64-linux-gnu/libvulkan_dzn.so"};
  void *h = NULL;
  for (size_t i = 0; i < 2 && !h; i++) h = dlopen(libs[i], RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    printf("  could not dlopen the ICD: %s\n", dlerror());
  } else {
    const char *syms[] = {"vkQueueSubmit2", "vkCmdPipelineBarrier2",
                          "vkCmdBeginRendering", "vkCreateRayTracingPipelinesKHR",
                          "vkGetPhysicalDeviceToolProperties"};
    for (size_t i = 0; i < sizeof(syms) / sizeof(syms[0]); i++)
      printf("  %-38s %s\n", syms[i], dlsym(h, syms[i]) ? "exported" : "ABSENT");
  }

  printf("\n=== VERDICT ===\n");
  int vk13_ok = has13 && f13.dynamicRendering && f13.synchronization2;
  int rt_ok = 0;
  for (uint32_t j = 0; j < ec; j++)
    if (strcmp(exts[j].extensionName, VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME) == 0) rt_ok = 1;
  printf("Vulkan 1.3 (dynamic rendering + sync2): %s\n", vk13_ok ? "provided" : "MISSING");
  printf("Ray tracing pipeline                  : %s\n", rt_ok ? "provided" : "MISSING");
  printf("Vulkan 1.2 features (timeline/BDA)    : %s\n", (tl && bda) ? "provided" : "partial");
  if (vk13_ok && rt_ok) {
    printf("\nGate 4 is not blocked by the driver's API level.\n");
    return 0;
  }
  printf("\nGate 4 is BLOCKED BY THE DRIVER'S API LEVEL, measured:\n");
  if (!vk13_ok) printf("  - the renderer references Vulkan 1.3 but the device advertises 1.2\n");
  if (!rt_ok) printf("  - the renderer references ray tracing but the extension is not exposed\n");
  printf("  This is a finding about Dzn, not about Deadlock, and it is the honest gate-4 result.\n");
  return 0;
}
