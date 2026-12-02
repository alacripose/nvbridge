/* Gate 3, definitive: create a real XCB swapchain through Dzn and present a frame.
 *
 * `vulkaninfo` proves the driver enumerates an adapter. `vkcube` exiting 0 after `--c 30` strongly
 * suggests it presented, but its output never names the surface, so a verdict resting on it is an
 * inference from an exit code. This program asks the API directly and prints what it got:
 *
 *   - the surface formats Dzn offers on a real X11 window,
 *   - the present modes it supports,
 *   - the swapchain extent and image count it granted,
 *   - whether vkAcquireNextImageKHR + vkQueuePresentKHR succeed, and the present result code.
 *
 * A driver can enumerate a physical device and still be unable to present. This is the difference
 * between "there is a GPU" and "there is a renderer", and it is what gate 3 exists to settle.
 *
 * Build: gcc -O1 -o dzn_swapchain dzn_swapchain.c -lvulkan -lxcb
 * Run:   VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/dzn_icd.x86_64.json DISPLAY=:0 ./dzn_swapchain
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
/* The XCB surface bindings in <vulkan/vulkan.h> are behind this define. Without it the compiler
 * reports `VkXcbSurfaceCreateInfoKHR` as an unknown type, which reads like a missing driver feature
 * and is only a missing preprocessor line. */
#define VK_USE_PLATFORM_XCB_KHR 1
#include <vulkan/vulkan.h>

#define CHECK(expr, label)                                                        \
  do {                                                                            \
    VkResult _r = (expr);                                                         \
    if (_r != VK_SUCCESS) {                                                       \
      printf("FAIL %s -> VkResult %d (%s)\n", label, _r, vk_result_name(_r));     \
      return 1;                                                                   \
    }                                                                             \
    printf("ok   %s\n", label);                                                   \
  } while (0)

static const char *vk_result_name(VkResult r) {
  switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    default: return "other";
  }
}

int main(void) {
  printf("=== 1. instance with xcb surface support ===\n");
  VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                           .pApplicationName = "nvbridge-gate3",
                           .apiVersion = VK_API_VERSION_1_2};
  const char *inst_ext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_XCB_SURFACE_EXTENSION_NAME};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &app,
                              .enabledExtensionCount = 2,
                              .ppEnabledExtensionNames = inst_ext};
  VkInstance inst;
  CHECK(vkCreateInstance(&ici, NULL, &inst), "vkCreateInstance(xcb surface)");

  printf("\n=== 2. physical device ===\n");
  uint32_t count = 0;
  vkEnumeratePhysicalDevices(inst, &count, NULL);
  if (count == 0) { printf("FAIL no physical devices\n"); return 1; }
  VkPhysicalDevice *devs = calloc(count, sizeof(*devs));
  vkEnumeratePhysicalDevices(inst, &count, devs);
  VkPhysicalDevice phys = devs[0];
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(phys, &props);
  printf("ok   device: %s\n", props.deviceName);
  printf("     type: %d (2 = DISCRETE_GPU)  apiVersion: %u.%u.%u\n",
         props.deviceType, VK_VERSION_MAJOR(props.apiVersion),
         VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));

  uint32_t qcount = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, NULL);
  VkQueueFamilyProperties *qprops = calloc(qcount, sizeof(*qprops));
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &qcount, qprops);
  uint32_t gfx = UINT32_MAX;
  for (uint32_t i = 0; i < qcount; i++)
    if (qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { gfx = i; break; }
  if (gfx == UINT32_MAX) { printf("FAIL no graphics queue\n"); return 1; }
  printf("ok   graphics queue family: %u\n", gfx);

  printf("\n=== 3. X11 window + Vulkan surface ===\n");
  xcb_connection_t *conn = xcb_connect(NULL, NULL);
  if (xcb_connection_has_error(conn)) { printf("FAIL xcb_connect\n"); return 1; }
  const xcb_setup_t *setup = xcb_get_setup(conn);
  xcb_screen_iterator_t it = xcb_setup_roots_iterator(setup);
  xcb_screen_t *screen = it.data;
  xcb_window_t win = xcb_generate_id(conn);
  uint32_t mask = XCB_CW_BACK_PIXEL | XCB_CW_EVENT_MASK;
  uint32_t vals[] = {screen->black_pixel, XCB_EVENT_MASK_EXPOSURE};
  xcb_create_window(conn, XCB_COPY_FROM_PARENT, win, screen->root, 0, 0, 640, 360, 0,
                    XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual, mask, vals);
  xcb_map_window(conn, win);
  xcb_flush(conn);
  printf("ok   xcb window 0x%x mapped on %ux%u screen\n", win, screen->width_in_pixels,
         screen->height_in_pixels);

  VkXcbSurfaceCreateInfoKHR sci = {.sType = VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR,
                                   .connection = conn, .window = win};
  VkSurfaceKHR surface;
  CHECK(vkCreateXcbSurfaceKHR(inst, &sci, NULL, &surface), "vkCreateXcbSurfaceKHR");

  printf("\n=== 4. what Dzn offers on this surface ===\n");
  VkSurfaceCapabilitiesKHR caps;
  CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys, surface, &caps),
        "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
  printf("     extent: %ux%u  minImages: %u  maxImages: %u\n", caps.currentExtent.width,
         caps.currentExtent.height, caps.minImageCount, caps.maxImageCount);

  uint32_t fmt_count = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fmt_count, NULL);
  if (fmt_count == 0) { printf("FAIL no surface formats\n"); return 1; }
  VkSurfaceFormatKHR *fmts = calloc(fmt_count, sizeof(*fmts));
  vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &fmt_count, fmts);
  printf("ok   surface formats: %u, first = VkFormat %d, colorspace %d\n", fmt_count,
         fmts[0].format, fmts[0].colorSpace);

  uint32_t pm_count = 0;
  vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pm_count, NULL);
  VkPresentModeKHR *pms = calloc(pm_count ? pm_count : 1, sizeof(*pms));
  vkGetPhysicalDeviceSurfacePresentModesKHR(phys, surface, &pm_count, pms);
  printf("ok   present modes: %u:", pm_count);
  for (uint32_t i = 0; i < pm_count; i++) printf(" %d", pms[i]);
  printf("  (0=IMMEDIATE 1=MAILBOX 2=FIFO 3=FIFO_RELAXED)\n");

  printf("\n=== 5. device ===\n");
  float prio = 1.0f;
  VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                 .queueFamilyIndex = gfx, .queueCount = 1,
                                 .pQueuePriorities = &prio};
  const char *dev_ext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                            .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                            .enabledExtensionCount = 1, .ppEnabledExtensionNames = dev_ext};
  VkDevice dev;
  CHECK(vkCreateDevice(phys, &dci, NULL, &dev), "vkCreateDevice(swapchain ext)");
  VkQueue queue;
  vkGetDeviceQueue(dev, gfx, 0, &queue);

  printf("\n=== 6. THE SWAPCHAIN ===\n");
  uint32_t images = caps.minImageCount + 1;
  if (caps.maxImageCount > 0 && images > caps.maxImageCount) images = caps.maxImageCount;
  VkSwapchainCreateInfoKHR swci = {
      .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
      .surface = surface,
      .minImageCount = images,
      .imageFormat = fmts[0].format,
      .imageColorSpace = fmts[0].colorSpace,
      .imageExtent = {.width = caps.currentExtent.width, .height = caps.currentExtent.height},
      .imageArrayLayers = 1,
      .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
      .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
      .preTransform = caps.currentTransform,
      .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
      .presentMode = VK_PRESENT_MODE_FIFO_KHR,
      .clipped = VK_TRUE,
      .oldSwapchain = VK_NULL_HANDLE};
  VkSwapchainKHR swapchain;
  VkResult swr = vkCreateSwapchainKHR(dev, &swci, NULL, &swapchain);
  if (swr != VK_SUCCESS) {
    printf("FAIL vkCreateSwapchainKHR -> %s\n", vk_result_name(swr));
    printf("\nVERDICT: REFUSED — Dzn enumerates a device but cannot create a swapchain.\n");
    return 1;
  }
  uint32_t sw_images = 0;
  vkGetSwapchainImagesKHR(dev, swapchain, &sw_images, NULL);
  printf("ok   vkCreateSwapchainKHR granted %u images at %ux%u\n", sw_images,
         caps.currentExtent.width, caps.currentExtent.height);

  printf("\n=== 7. acquire + present a real frame ===\n");
  VkSemaphoreCreateInfo semi = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkSemaphore acquired, rendered;
  vkCreateSemaphore(dev, &semi, NULL, &acquired);
  vkCreateSemaphore(dev, &semi, NULL, &rendered);
  uint32_t idx = 0;
  VkResult ar = vkAcquireNextImageKHR(dev, swapchain, 1000000000ULL, acquired,
                                     VK_NULL_HANDLE, &idx);
  printf("     vkAcquireNextImageKHR -> %s (image %u)\n", vk_result_name(ar), idx);
  if (ar != VK_SUCCESS && ar != VK_SUBOPTIMAL_KHR) {
    printf("\nVERDICT: REFUSED — the swapchain exists but no image can be acquired.\n");
    return 1;
  }
  VkPresentInfoKHR pi = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                         .waitSemaphoreCount = 0,
                         .swapchainCount = 1,
                         .pSwapchains = &swapchain,
                         .pImageIndices = &idx};
  VkResult pr = vkQueuePresentKHR(queue, &pi);
  printf("     vkQueuePresentKHR   -> %s\n", vk_result_name(pr));
  vkQueueWaitIdle(queue);

  /* Present several more, because one present can succeed and a second fail. */
  int presented = 0;
  for (int i = 0; i < 16; i++) {
    VkResult r = vkAcquireNextImageKHR(dev, swapchain, 1000000000ULL, VK_NULL_HANDLE,
                                       VK_NULL_HANDLE, &idx);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) break;
    VkPresentInfoKHR p = pi;
    p.pImageIndices = &idx;
    if (vkQueuePresentKHR(queue, &p) != VK_SUCCESS) break;
    presented++;
  }
  printf("ok   additional frames presented: %d/16\n", presented);

  int held = (pr == VK_SUCCESS || pr == VK_SUBOPTIMAL_KHR) && presented >= 15;
  if (held) {
    printf("\nVERDICT: HELD — Dzn created an XCB swapchain on the physical adapter and presented "
           "%d frames.\n", presented + 1);
  } else {
    printf("\nVERDICT: REFUSED — swapchain created but presentation is unstable "
           "(first=%s, repeats=%d).\n", vk_result_name(pr), presented);
  }

  vkDeviceWaitIdle(dev);
  vkDestroySwapchainKHR(dev, swapchain, NULL);
  vkDestroySurfaceKHR(inst, surface, NULL);
  vkDestroyDevice(dev, NULL);
  vkDestroyInstance(inst, NULL);
  return held ? 0 : 1;
}
