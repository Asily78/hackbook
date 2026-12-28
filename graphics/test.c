// SPDX-License-Identifier: GPL-3.0-or-later
/* Draws into Android's memory with the driver of the GPU, and says whether the picture is right. own-gpu-test HAL.so [USAGE] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <unistd.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vk_android_native_buffer.h>
#include <hardware/hwvulkan.h>
#include <android/hardware_buffer.h>
extern const native_handle_t *AHardwareBuffer_getNativeHandle(const AHardwareBuffer *);
#define P(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)
#define F(n) PFN_##n n = (PFN_##n)(void *)gi(in, #n); if (!n) P("no %s\n", #n);
#define D(n) PFN_##n n = (PFN_##n)(void *)gd(dev, #n); if (!n) P("no %s\n", #n);
#define R(what, e) do { VkResult r_ = (e); P("%s: %d\n", what, r_); if (r_ && r_ != VK_INCOMPLETE) return 1; } while (0)
int main(int c, char **v)
{
	uint64_t usage = c > 2 ? strtoull(v[2], 0, 0) : 0x300;	// For the GPU to read and draw
	int *late = dlsym(RTLD_DEFAULT, "drm_shim_asleep"); if (late) { AHardwareBuffer_Desc d = { .width = 64, .height = 64, .layers = 1, .format = 1, .usage = usage }; AHardwareBuffer *b; *late = 1; P("first buffer: %d\n", AHardwareBuffer_allocate(&d, &b)); *late = 0; }
	void *l = dlopen(v[1], RTLD_NOW); if (!l) { P("load: %s\n", dlerror()); return 1; }
	hwvulkan_module_t *m = dlsym(l, "HMI"); hwvulkan_device_t *h = 0;
	int e = m->common.methods->open(&m->common, HWVULKAN_DEVICE_0, (hw_device_t **)&h); P("open %s: %d\n", m->common.name, e); if (e) return 1;
	PFN_vkGetInstanceProcAddr gi = h->GetInstanceProcAddr; VkInstance in = 0;
	VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3 };
	VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai };
	R("instance", h->CreateInstance(&ici, 0, &in));
	F(vkEnumeratePhysicalDevices) F(vkGetPhysicalDeviceProperties2) F(vkCreateDevice) F(vkGetDeviceProcAddr) F(vkEnumerateDeviceExtensionProperties) F(vkGetPhysicalDeviceImageFormatProperties2) F(vkGetPhysicalDeviceMemoryProperties)
	uint32_t n = 1; VkPhysicalDevice pd = 0; VkResult r = vkEnumeratePhysicalDevices(in, &n, &pd); P("devices: %d, %u\n", r, n); if (!n || r < 0) _exit(2);
	VkPhysicalDeviceProperties2 p = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; vkGetPhysicalDeviceProperties2(pd, &p); P("name: %s, Vulkan %x\n", p.properties.deviceName, p.properties.apiVersion);
	static VkExtensionProperties x[400]; n = 400; vkEnumerateDeviceExtensionProperties(pd, 0, &n, x); P("extensions: %u", n); for (uint32_t i = 0; i < n; i++) if (strstr(x[i].extensionName, "ANDROID") || strstr(x[i].extensionName, "dma_buf")) P(" %s", x[i].extensionName); P("\n");
	const char *ex[] = { "VK_ANDROID_native_buffer", "VK_ANDROID_external_memory_android_hardware_buffer" };
	float q = 1; VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &q };
	VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 2, .ppEnabledExtensionNames = ex }; VkDevice dev = 0;
	R("device", vkCreateDevice(pd, &di, 0, &dev)); PFN_vkGetDeviceProcAddr gd = vkGetDeviceProcAddr;
	D(vkCreateImage) D(vkGetAndroidHardwareBufferPropertiesANDROID) D(vkAllocateMemory) D(vkBindImageMemory2) D(vkGetImageMemoryRequirements) D(vkCreateImageView) D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer) D(vkQueueSubmit) D(vkDeviceWaitIdle) D(vkCmdPipelineBarrier) D(vkCmdClearColorImage) D(vkDestroyImage) D(vkFreeMemory) D(vkAcquireImageANDROID) D(vkQueueSignalReleaseImageANDROID) D(vkGetSwapchainGrallocUsageANDROID) D(vkDestroyImageView)
	D(vkCmdBeginRendering) D(vkCmdEndRendering)
	int bad = 0, us = 0; R("window usage", vkGetSwapchainGrallocUsageANDROID(dev, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, &us)); P("  %x\n", us);
	static const struct { uint32_t w, h, f, vf; } t[] = { { 100, 50, 1, 37 }, { 2560, 1664, 1, 37 }, { 64, 64, 4, 4 }, { 333, 77, 1, 37 } };
	VkQueue Q; vkGetDeviceQueue(dev, 0, 0, &Q); VkCommandPoolCreateInfo pi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; VkCommandPool cp; R("pool", vkCreateCommandPool(dev, &pi, 0, &cp));
	for (int way = 0; way < 2; way++) for (unsigned i = 0; i < sizeof t / sizeof *t; i++) {
		P("%s %ux%u format %u\n", way ? "WINDOW" : "BUFFER", t[i].w, t[i].h, t[i].vf);
		AHardwareBuffer_Desc d = { .width = t[i].w, .height = t[i].h, .layers = 1, .format = t[i].f, .usage = usage }; AHardwareBuffer *b = 0; if (AHardwareBuffer_allocate(&d, &b)) { P("no buffer\n"); bad |= t[i].vf == 37; continue; } AHardwareBuffer_describe(b, &d);
		VkExternalMemoryImageCreateInfo xi = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID };
		VkNativeBufferANDROID nb = { VK_STRUCTURE_TYPE_NATIVE_BUFFER_ANDROID, .handle = AHardwareBuffer_getNativeHandle(b), .stride = d.stride, .format = t[i].f, .usage = usage };
		VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = way ? (void *)&nb : (void *)&xi, .imageType = VK_IMAGE_TYPE_2D, .format = t[i].vf, .extent = { t[i].w, t[i].h, 1 }, .mipLevels = 1, .arrayLayers = 1, .samples = 1, .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT }; VkImage im; VkDeviceMemory me = 0;
		if (!way) {
			VkPhysicalDeviceExternalImageFormatInfo ef = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO, .handleType = xi.handleTypes };
			VkPhysicalDeviceImageFormatInfo2 fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &ef, ii.format, ii.imageType, ii.tiling, ii.usage, 0 }; VkImageFormatProperties2 fp = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
			P(" supported: %d", vkGetPhysicalDeviceImageFormatProperties2(pd, &fi, &fp)); P(" up to %u\n", fp.imageFormatProperties.maxExtent.width);
			VkAndroidHardwareBufferFormatPropertiesANDROID fo = { VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID }; VkAndroidHardwareBufferPropertiesANDROID bp = { VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, &fo };
			R(" properties", vkGetAndroidHardwareBufferPropertiesANDROID(dev, b, &bp)); P("  %llu bytes, memory %x, format %d\n", (unsigned long long)bp.allocationSize, bp.memoryTypeBits, fo.format);
			R(" image", vkCreateImage(dev, &ii, 0, &im));
			VkMemoryDedicatedAllocateInfo de = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = im }; VkImportAndroidHardwareBufferInfoANDROID ib = { VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, &de, b };
			VkMemoryAllocateInfo al = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ib, bp.allocationSize, __builtin_ctz(bp.memoryTypeBits) }; R(" memory", vkAllocateMemory(dev, &al, 0, &me));
			VkBindImageMemoryInfo bi = { VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, 0, im, me, 0 }; R(" bind", vkBindImageMemory2(dev, 1, &bi));
		} else { R(" image", vkCreateImage(dev, &ii, 0, &im)); R(" acquire", vkAcquireImageANDROID(dev, im, -1, 0, 0)); }
		VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = im, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = ii.format, .subresourceRange = { 1, 0, 1, 0, 1 } }; VkImageView iv; R(" view", vkCreateImageView(dev, &vi, 0, &iv));
		VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, 0, cp, 0, 1 }; VkCommandBuffer cb; vkAllocateCommandBuffers(dev, &ca, &cb); VkCommandBufferBeginInfo be = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; vkBeginCommandBuffer(cb, &be);
		VkImageMemoryBarrier ba = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, 0, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0, VK_IMAGE_LAYOUT_GENERAL, -1u, -1u, im, vi.subresourceRange }; vkCmdPipelineBarrier(cb, 1, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, 0, 0, 0, 1, &ba);
		VkRenderingAttachmentInfo at = { VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = iv, .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .clearValue.color.float32 = { 1, .5, .25, 1 } };
		VkRenderingInfo ri = { VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea.extent = { t[i].w, t[i].h }, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &at }; vkCmdBeginRendering(cb, &ri); vkCmdEndRendering(cb);
		R(" record", vkEndCommandBuffer(cb)); VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb }; R(" submit", vkQueueSubmit(Q, 1, &si, 0));
		if (way) { int f = -2; R(" present", vkQueueSignalReleaseImageANDROID(Q, 0, 0, im, &f)); P("  fence %d\n", f); if (f >= 0) close(f); }
		R(" idle", vkDeviceWaitIdle(dev)); 
		void *px = 0; if (!AHardwareBuffer_lock(b, 3, -1, 0, &px)) { int ok = 1; if (t[i].vf == 37) for (uint32_t y = 0; y < t[i].h; y += 7) for (uint32_t x = 0; x < t[i].w; x += 5) ok &= ((uint32_t *)px)[y * d.stride + x] == 0xff4080ff; P("  first pixel %08x, %s\n", *(uint32_t *)px, ok ? "right" : "WRONG"); bad |= !ok; AHardwareBuffer_unlock(b, 0); }
		vkDestroyImageView(dev, iv, 0); vkDestroyImage(dev, im, 0); if (me) vkFreeMemory(dev, me, 0); AHardwareBuffer_release(b);
	}
	/* The pictures of videos. Android's desktop ends when the GPU cannot take one: as NV12, and as three planes in one of many widths */
	D(vkCreateSamplerYcbcrConversion)
	static const struct { uint32_t w, h, f; } y[] = { { 854, 480, 0x32315659 }, { 1920, 1080, 0x32315659 }, { 426, 240, 0x32315659 }, { 854, 480, 35 }, { 1280, 720, 35 } };
	for (unsigned i = 0; i < sizeof y / sizeof *y; i++) {
		P("VIDEO %ux%u format %x\n", y[i].w, y[i].h, y[i].f);
		AHardwareBuffer_Desc d = { .width = y[i].w, .height = y[i].h, .layers = 1, .format = y[i].f, .usage = 0x133 }; AHardwareBuffer *b = 0; if (AHardwareBuffer_allocate(&d, &b)) { P(" no buffer: -1\n"); bad = 1; continue; }
		VkAndroidHardwareBufferFormatPropertiesANDROID fo = { VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID }; VkAndroidHardwareBufferPropertiesANDROID bp = { VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, &fo };
		R(" properties", vkGetAndroidHardwareBufferPropertiesANDROID(dev, b, &bp)); P("  %llu bytes, memory %x, format %d, external %llx\n", (unsigned long long)bp.allocationSize, bp.memoryTypeBits, fo.format, (unsigned long long)fo.externalFormat);
		VkExternalFormatANDROID ex = { VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID, 0, fo.externalFormat }; VkExternalMemoryImageCreateInfo xi = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, &ex, VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID };
		VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &xi, 0, VK_IMAGE_TYPE_2D, 0, { y[i].w, y[i].h, 1 }, 1, 1, 1, .usage = VK_IMAGE_USAGE_SAMPLED_BIT }; VkImage im; VkDeviceMemory me; R(" image", vkCreateImage(dev, &ii, 0, &im));
		VkMemoryDedicatedAllocateInfo de = { VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = im }; VkImportAndroidHardwareBufferInfoANDROID ib = { VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, &de, b };
		VkMemoryAllocateInfo al = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ib, bp.allocationSize, __builtin_ctz(bp.memoryTypeBits) }; R(" memory", vkAllocateMemory(dev, &al, 0, &me)); VkBindImageMemoryInfo bi = { VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, 0, im, me, 0 }; R(" bind", vkBindImageMemory2(dev, 1, &bi));
		VkSamplerYcbcrConversionCreateInfo yc = { VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO, &ex, 0, fo.suggestedYcbcrModel, fo.suggestedYcbcrRange, fo.samplerYcbcrConversionComponents, fo.suggestedXChromaOffset, fo.suggestedYChromaOffset }; VkSamplerYcbcrConversion co; R(" colours", vkCreateSamplerYcbcrConversion(dev, &yc, 0, &co));
		VkSamplerYcbcrConversionInfo yi = { VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO, 0, co }; VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &yi, .image = im, .viewType = VK_IMAGE_VIEW_TYPE_2D, .subresourceRange = { 1, 0, 1, 0, 1 } }; VkImageView iv; R(" view", vkCreateImageView(dev, &vi, 0, &iv));
		vkDestroyImageView(dev, iv, 0); vkDestroyImage(dev, im, 0); vkFreeMemory(dev, me, 0); AHardwareBuffer_release(b);
	}
	P(bad ? "WRONG PICTURE\n" : "ALL DONE\n"); _exit(bad);
}
