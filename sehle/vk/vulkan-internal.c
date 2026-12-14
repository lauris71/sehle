//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-render-pass.h>
#include <sehle/vk/vulkan-swapchain.h>
#include <sehle/vk/vulkan-pipeline.h>
#include <sehle/vk/vulkan-post-process.h>

/* Descriptor pool sizing; the exact per-material layout is finalized when the
 * uniform model lands (vulkan-migration.md Phase 3). These are generous
 * bootstrap budgets. */
#define SEHLE_VK_DESCRIPTOR_POOL_MAX_SETS 256
#define SEHLE_VK_DESCRIPTOR_POOL_UNIFORM_BUFFERS 512
#define SEHLE_VK_DESCRIPTOR_POOL_COMBINED_SAMPLERS 1024
#define SEHLE_VK_DESCRIPTOR_POOL_STORAGE_BUFFERS 128
#define SEHLE_VK_DESCRIPTOR_POOL_INPUT_ATTACHMENTS 64

#ifdef SEHLE_VK_VALIDATION
static VkBool32 VKAPI_CALL
vk_debug_callback (VkDebugUtilsMessageSeverityFlagBitsEXT severity,
	VkDebugUtilsMessageTypeFlagsEXT type,
	const VkDebugUtilsMessengerCallbackDataEXT *data,
	void *user)
{
	const char *sev = "UNKNOWN";
	if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) sev = "ERROR";
	else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) sev = "WARNING";
	else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT) sev = "INFO";
	else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT) sev = "VERBOSE";

	(void) type;
	(void) user;

	if (data->pMessageIdName) {
		fprintf (stderr, "SehleVulkan[%s] (%s): %s\n", sev, data->pMessageIdName, data->pMessage);
	} else {
		fprintf (stderr, "SehleVulkan[%s]: %s\n", sev, data->pMessage);
	}
	return VK_FALSE;
}
#endif

static int
instance_layer_available (const char *name)
{
	uint32_t count = 0;
	vkEnumerateInstanceLayerProperties (&count, NULL);
	if (!count) return 0;
	VkLayerProperties *props = (VkLayerProperties *) malloc (count * sizeof (VkLayerProperties));
	vkEnumerateInstanceLayerProperties (&count, props);
	int found = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (strcmp (props[i].layerName, name) == 0) { found = 1; break; }
	}
	free (props);
	return found;
}

static int
instance_extension_available (const char *name)
{
	uint32_t count = 0;
	if (vkEnumerateInstanceExtensionProperties (NULL, &count, NULL) != VK_SUCCESS) return 0;
	if (!count) return 0;
	VkExtensionProperties *props = (VkExtensionProperties *) malloc (count * sizeof (VkExtensionProperties));
	vkEnumerateInstanceExtensionProperties (NULL, &count, props);
	int found = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (strcmp (props[i].extensionName, name) == 0) { found = 1; break; }
	}
	free (props);
	return found;
}

static int
device_extension_available (VkPhysicalDevice device, const char *name)
{
	uint32_t count = 0;
	if (vkEnumerateDeviceExtensionProperties (device, NULL, &count, NULL) != VK_SUCCESS) return 0;
	if (!count) return 0;
	VkExtensionProperties *props = (VkExtensionProperties *) malloc (count * sizeof (VkExtensionProperties));
	vkEnumerateDeviceExtensionProperties (device, NULL, &count, props);
	int found = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (strcmp (props[i].extensionName, name) == 0) { found = 1; break; }
	}
	free (props);
	return found;
}

static int
find_queue_family (VkPhysicalDevice device, VkQueueFlags required, VkQueueFlags not_wanted)
{
	uint32_t count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties (device, &count, NULL);
	if (!count) return -1;
	VkQueueFamilyProperties *props = (VkQueueFamilyProperties *) malloc (count * sizeof (VkQueueFamilyProperties));
	vkGetPhysicalDeviceQueueFamilyProperties (device, &count, props);
	int chosen = -1;
	for (uint32_t i = 0; i < count; i++) {
		if ((props[i].queueFlags & required) != required) continue;
		if (not_wanted && (props[i].queueFlags & not_wanted)) continue;
		chosen = (int) i;
		break;
	}
	free (props);
	return chosen;
}

static VkResult
create_instance (SehleVkEngine *vk, unsigned int *validate)
{
	unsigned int use_validation = 0;
#ifdef SEHLE_VK_VALIDATION
	use_validation = *validate;
#endif
	if (use_validation && !instance_layer_available ("VK_LAYER_KHRONOS_validation")) {
		fprintf (stderr, "SehleVulkan: VK_LAYER_KHRONOS_validation not available; disabling validation\n");
		use_validation = 0;
	}
	if (use_validation && !instance_extension_available (VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
		fprintf (stderr, "SehleVulkan: VK_EXT_debug_utils not available; disabling validation\n");
		use_validation = 0;
	}

	const int portability = instance_extension_available ("VK_KHR_portability_enumeration");
	/* VK_KHR_swapchain (device extension) requires VK_KHR_surface at instance
	 * scope; enable it now even though no surface object is created yet. */
	const int surface = instance_extension_available (VK_KHR_SURFACE_EXTENSION_NAME);
	/* MoltenVK surfaces: SDL_Vulkan_CreateSurface uses one of these. */
	const int metal_surface = instance_extension_available ("VK_EXT_metal_surface");
	const int macos_surface = instance_extension_available ("VK_MVK_macos_surface");

	const char *extensions[5];
	uint32_t n_extensions = 0;
	if (portability) extensions[n_extensions++] = "VK_KHR_portability_enumeration";
	if (surface) extensions[n_extensions++] = VK_KHR_SURFACE_EXTENSION_NAME;
	if (metal_surface) extensions[n_extensions++] = "VK_EXT_metal_surface";
	if (macos_surface) extensions[n_extensions++] = "VK_MVK_macos_surface";
	if (use_validation) extensions[n_extensions++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;

	const char *layer = "VK_LAYER_KHRONOS_validation";

	VkApplicationInfo app;
	memset (&app, 0, sizeof (app));
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.pApplicationName = "libsehle";
	app.applicationVersion = VK_MAKE_API_VERSION (0, 0, 1, 0);
	app.pEngineName = "libsehle";
	app.engineVersion = VK_MAKE_API_VERSION (0, 0, 1, 0);
	app.apiVersion = VK_API_VERSION_1_3;

	VkInstanceCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &app;
	info.enabledExtensionCount = n_extensions;
	info.ppEnabledExtensionNames = extensions;
	if (use_validation) {
		info.enabledLayerCount = 1;
		info.ppEnabledLayerNames = &layer;
	}
	if (portability) {
		info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
	}

#ifdef SEHLE_VK_VALIDATION
	VkDebugUtilsMessengerCreateInfoEXT debug_info;
	memset (&debug_info, 0, sizeof (debug_info));
	if (use_validation) {
		debug_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
		debug_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		debug_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
			VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
		debug_info.pfnUserCallback = vk_debug_callback;
		info.pNext = &debug_info;
	}
#endif

	VkResult result = vkCreateInstance (&info, NULL, &vk->instance);
	if (result == VK_SUCCESS) {
		*validate = use_validation;
#ifdef SEHLE_VK_VALIDATION
		if (use_validation) {
			PFN_vkCreateDebugUtilsMessengerEXT create_messenger =
				(PFN_vkCreateDebugUtilsMessengerEXT) vkGetInstanceProcAddr (vk->instance, "vkCreateDebugUtilsMessengerEXT");
			if (create_messenger) {
				create_messenger (vk->instance, &debug_info, NULL, &vk->messenger);
			}
		}
#endif
	} else {
		fprintf (stderr, "SehleVulkan: vkCreateInstance failed: %d\n", (int) result);
	}
	return result;
}

static VkResult
pick_physical_device (SehleVkEngine *vk)
{
	uint32_t count = 0;
	if (vkEnumeratePhysicalDevices (vk->instance, &count, NULL) != VK_SUCCESS || !count) {
		fprintf (stderr, "SehleVulkan: no physical devices found\n");
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	VkPhysicalDevice *devices = (VkPhysicalDevice *) malloc (count * sizeof (VkPhysicalDevice));
	vkEnumeratePhysicalDevices (vk->instance, &count, devices);

	vk->physical_device = VK_NULL_HANDLE;
	for (uint32_t i = 0; i < count; i++) {
		int graphics = find_queue_family (devices[i], VK_QUEUE_GRAPHICS_BIT, 0);
		if (graphics < 0) continue;
		vk->physical_device = devices[i];
		break;
	}
	free (devices);

	if (vk->physical_device == VK_NULL_HANDLE) {
		fprintf (stderr, "SehleVulkan: no physical device with a graphics queue\n");
		return VK_ERROR_INITIALIZATION_FAILED;
	}

	vkGetPhysicalDeviceProperties (vk->physical_device, &vk->device_properties);
	vk->graphics_family = find_queue_family (vk->physical_device, VK_QUEUE_GRAPHICS_BIT, 0);
	vk->transfer_family = find_queue_family (vk->physical_device, VK_QUEUE_TRANSFER_BIT, VK_QUEUE_GRAPHICS_BIT);
	if (vk->transfer_family < 0) vk->transfer_family = vk->graphics_family;
	/* Present capability needs a surface; MoltenVK exposes a single combined
	 * family, so assume present == graphics until a surface is created. */
	vk->present_family = vk->graphics_family;

	return VK_SUCCESS;
}

static VkResult
create_logical_device (SehleVkEngine *vk)
{
	float priority = 1.0f;

	uint32_t families[2];
	uint32_t n_families = 0;
	families[n_families++] = (uint32_t) vk->graphics_family;
	if ((int) vk->transfer_family != vk->graphics_family) families[n_families++] = (uint32_t) vk->transfer_family;

	VkDeviceQueueCreateInfo queue_infos[2];
	memset (queue_infos, 0, sizeof (queue_infos));
	for (uint32_t i = 0; i < n_families; i++) {
		queue_infos[i].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
		queue_infos[i].queueFamilyIndex = families[i];
		queue_infos[i].queueCount = 1;
		queue_infos[i].pQueuePriorities = &priority;
	}

	const char *extensions[2];
	uint32_t n_extensions = 0;
	if (device_extension_available (vk->physical_device, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
		extensions[n_extensions++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
	} else {
		fprintf (stderr, "SehleVulkan: VK_KHR_swapchain not advertised\n");
	}
	if (device_extension_available (vk->physical_device, "VK_KHR_portability_subset")) {
		extensions[n_extensions++] = "VK_KHR_portability_subset";
	}

	VkDeviceCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	info.queueCreateInfoCount = n_families;
	info.pQueueCreateInfos = queue_infos;
	info.enabledExtensionCount = n_extensions;
	info.ppEnabledExtensionNames = extensions;

	/* Vulkan 1.3 features. GLSL `discard` lowers to OpDemoteToHelperInvocation
	 * (correctly allowing discard + derivatives), which needs this feature. */
	VkPhysicalDeviceVulkan13Features features13;
	memset (&features13, 0, sizeof (features13));
	features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
	features13.shaderDemoteToHelperInvocation = VK_TRUE;
	info.pNext = &features13;

	VkResult result = vkCreateDevice (vk->physical_device, &info, NULL, &vk->device);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateDevice failed: %d\n", (int) result);
		return result;
	}

	vkGetDeviceQueue (vk->device, (uint32_t) vk->graphics_family, 0, &vk->graphics_queue);
	vk->present_queue = vk->graphics_queue;
	vkGetDeviceQueue (vk->device, (uint32_t) vk->transfer_family, 0, &vk->transfer_queue);

	return VK_SUCCESS;
}

static VkFormat
pick_format (VkPhysicalDevice device, const VkFormat *candidates, unsigned int n, VkFormatFeatureFlags features)
{
	for (unsigned int i = 0; i < n; i++) {
		VkFormatProperties props;
		vkGetPhysicalDeviceFormatProperties (device, candidates[i], &props);
		if ((props.optimalTilingFeatures & features) == features) return candidates[i];
	}
	return VK_FORMAT_UNDEFINED;
}

static void
pick_formats (SehleVkEngine *vk)
{
	const VkFormatFeatureFlags color_features =
		VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
	const VkFormatFeatureFlags depth_features = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;

	const VkFormat color_candidates[] = {
		VK_FORMAT_R8G8B8A8_UNORM,
		VK_FORMAT_B8G8R8A8_UNORM
	};
	const VkFormat srgb_candidates[] = {
		VK_FORMAT_R8G8B8A8_SRGB,
		VK_FORMAT_B8G8R8A8_SRGB
	};
	const VkFormat depth_candidates[] = {
		VK_FORMAT_D32_SFLOAT,
		VK_FORMAT_D24_UNORM_S8_UINT,
		VK_FORMAT_D16_UNORM
	};
	const VkFormat depth_stencil_candidates[] = {
		VK_FORMAT_D24_UNORM_S8_UINT,
		VK_FORMAT_D32_SFLOAT_S8_UINT
	};
	const VkFormat normal_candidates[] = {
		VK_FORMAT_R16G16B16A16_SFLOAT,
		VK_FORMAT_A2B10G10R10_UNORM_PACK32,
		VK_FORMAT_R8G8B8A8_UNORM
	};
	const VkFormat albedo_candidates[] = {
		VK_FORMAT_R8G8B8A8_UNORM,
		VK_FORMAT_R16G16B16A16_SFLOAT
	};
	const VkFormat specular_candidates[] = {
		VK_FORMAT_R8G8B8A8_UNORM,
		VK_FORMAT_R16G16B16A16_SFLOAT
	};

	vk->color_format = pick_format (vk->physical_device, color_candidates, 2, color_features);
	vk->srgb_color_format = pick_format (vk->physical_device, srgb_candidates, 2, color_features);
	vk->depth_format = pick_format (vk->physical_device, depth_candidates, 3, depth_features);
	vk->depth_stencil_format = pick_format (vk->physical_device, depth_stencil_candidates, 2, depth_features);
	vk->normal_format = pick_format (vk->physical_device, normal_candidates, 3, color_features);
	vk->albedo_format = pick_format (vk->physical_device, albedo_candidates, 2, color_features);
	vk->specular_format = pick_format (vk->physical_device, specular_candidates, 2, color_features);

	/* Warn about the MoltenVK gotcha: no RGB8 (3-channel) render/transfer. */
	if (!sehle_vk_engine_format_supported (vk, VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
		fprintf (stderr, "SehleVulkan: RGB8 (VK_FORMAT_R8G8B8_UNORM) is not supported; use an RGBA8/BGRA8 format\n");
	}
}

static VkResult
create_pools (SehleVkEngine *vk)
{
	VkCommandPoolCreateInfo cmd;
	memset (&cmd, 0, sizeof (cmd));
	cmd.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	cmd.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	cmd.queueFamilyIndex = (uint32_t) vk->graphics_family;

	VkResult result = vkCreateCommandPool (vk->device, &cmd, NULL, &vk->command_pool);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateCommandPool failed: %d\n", (int) result);
		return result;
	}

	VkDescriptorPoolSize sizes[4];
	sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	sizes[0].descriptorCount = SEHLE_VK_DESCRIPTOR_POOL_UNIFORM_BUFFERS;
	sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	sizes[1].descriptorCount = SEHLE_VK_DESCRIPTOR_POOL_COMBINED_SAMPLERS;
	sizes[2].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
	sizes[2].descriptorCount = SEHLE_VK_DESCRIPTOR_POOL_STORAGE_BUFFERS;
	sizes[3].type = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
	sizes[3].descriptorCount = SEHLE_VK_DESCRIPTOR_POOL_INPUT_ATTACHMENTS;

	VkDescriptorPoolCreateInfo pool;
	memset (&pool, 0, sizeof (pool));
	pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
	pool.maxSets = SEHLE_VK_DESCRIPTOR_POOL_MAX_SETS;
	pool.poolSizeCount = 4;
	pool.pPoolSizes = sizes;

	result = vkCreateDescriptorPool (vk->device, &pool, NULL, &vk->descriptor_pool);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateDescriptorPool failed: %d\n", (int) result);
		return result;
	}

	VkCommandBufferAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	alloc.commandPool = vk->command_pool;
	alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	alloc.commandBufferCount = SEHLE_VK_MAX_FRAMES_IN_FLIGHT;

	result = vkAllocateCommandBuffers (vk->device, &alloc, vk->command_buffers);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateCommandBuffers failed: %d\n", (int) result);
		return result;
	}

	return VK_SUCCESS;
}

SehleVkEngine *
sehle_vk_engine_new (unsigned int validate)
{
	SehleVkEngine *vk = (SehleVkEngine *) calloc (1, sizeof (SehleVkEngine));
	if (!vk) return NULL;

	vk->graphics_family = -1;
	vk->present_family = -1;
	vk->transfer_family = -1;

	if (create_instance (vk, &validate) != VK_SUCCESS) goto error;
	if (pick_physical_device (vk) != VK_SUCCESS) goto error;
	if (create_logical_device (vk) != VK_SUCCESS) goto error;
	pick_formats (vk);
	if (create_pools (vk) != VK_SUCCESS) goto error;
	if (!sehle_vk_pipeline_layouts_create (vk)) goto error;

	fprintf (stderr, "SehleVulkan: using device '%s'\n", vk->device_properties.deviceName);
	return vk;

error:
	fprintf (stderr, "SehleVulkan: initialization failed\n");
	sehle_vk_engine_delete (vk);
	return NULL;
}

void
sehle_vk_engine_delete (SehleVkEngine *vk)
{
	if (!vk) return;

	/* Synchronize before teardown: the present path uses the shared command
	 * buffer and queue. */
	if (vk->device != VK_NULL_HANDLE) {
		vkDeviceWaitIdle (vk->device);
	}

	/* Surface resources (swap chain -> framebuffers/views -> render pass ->
	 * surface). */
	if (vk->post_process) {
		sehle_vk_post_process_delete (vk->post_process);
		vk->post_process = NULL;
	}
	if (vk->swapchain) {
		sehle_vk_swapchain_delete (vk->swapchain);
		vk->swapchain = NULL;
	}
	if (vk->present_render_pass) {
		sehle_vk_render_pass_delete (vk->present_render_pass);
		vk->present_render_pass = NULL;
	}
	if (vk->instance != VK_NULL_HANDLE && vk->surface != VK_NULL_HANDLE) {
		vkDestroySurfaceKHR (vk->instance, vk->surface, NULL);
		vk->surface = VK_NULL_HANDLE;
	}

	if (vk->device != VK_NULL_HANDLE) {
		if (vk->command_pool != VK_NULL_HANDLE) {
			vkFreeCommandBuffers (vk->device, vk->command_pool, SEHLE_VK_MAX_FRAMES_IN_FLIGHT, vk->command_buffers);
		}
		if (vk->pipeline_cache || vk->pipeline_layout != VK_NULL_HANDLE || vk->descriptor_set_layout != VK_NULL_HANDLE) {
			sehle_vk_pipeline_layouts_destroy (vk);
		}
		if (vk->descriptor_pool != VK_NULL_HANDLE) {
			vkDestroyDescriptorPool (vk->device, vk->descriptor_pool, NULL);
		}
		if (vk->command_pool != VK_NULL_HANDLE) {
			vkDestroyCommandPool (vk->device, vk->command_pool, NULL);
		}
		vkDestroyDevice (vk->device, NULL);
	}

#ifdef SEHLE_VK_VALIDATION
	if (vk->instance != VK_NULL_HANDLE && vk->messenger != VK_NULL_HANDLE) {
		PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger =
			(PFN_vkDestroyDebugUtilsMessengerEXT) vkGetInstanceProcAddr (vk->instance, "vkDestroyDebugUtilsMessengerEXT");
		if (destroy_messenger) destroy_messenger (vk->instance, vk->messenger, NULL);
		vk->messenger = VK_NULL_HANDLE;
	}
#endif

	if (vk->instance != VK_NULL_HANDLE) {
		vkDestroyInstance (vk->instance, NULL);
	}

	free (vk);
}

unsigned int
sehle_vk_engine_format_supported (SehleVkEngine *vk, VkFormat format, VkFormatFeatureFlags features)
{
	if (!vk || vk->physical_device == VK_NULL_HANDLE) return 0;
	VkFormatProperties props;
	vkGetPhysicalDeviceFormatProperties (vk->physical_device, format, &props);
	return ((props.optimalTilingFeatures & features) == features) ? 1 : 0;
}