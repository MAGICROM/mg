
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #define VK_USE_PLATFORM_WIN32_KHR
#elif defined(__linux__)
    #define VK_USE_PLATFORM_WAYLAND_KHR
#endif

#include "mg_vulkan.h"

// ============================================================================
// 0. CLASSES STATIQUES 
// ============================================================================

//Un pour pointer sur vulkan, ma carte graphique et le driver
mg_vulkan Vvulkan_Static = {0};
mg_vulkan* mg_get_vulkan(void) {
    return &Vvulkan_Static;
}

VkDevice mg_get_device(void) {
    return Vvulkan_Static.device;
}

//Un pour pointer sur la swapchain qui contient les frames
mg_swapchain Vswapchain_Static;
mg_swapchain* mg_get_swapchain(void) {
    return &Vswapchain_Static;
}

// ============================================================================
// 1. OUVERTURE DE L'INSTANCE (MULTIPLATEFORME)
// ============================================================================

static void mg_init_imgui_vulkan(mg_vulkan* v, mg_swapchain* sc)
{
    VkDescriptorPoolSize poolSizes[] = {
    { .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .descriptorCount = 16 },
    { .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 512 },
    { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,         .descriptorCount = 100 },
    { .type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         .descriptorCount = 100 },
    { .type = VK_DESCRIPTOR_TYPE_SAMPLER,               .descriptorCount = 32 }, // <-- À ajouter
    { .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC,               .descriptorCount = 32 }, // <-- À ajouter
    { .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .descriptorCount = 128 },
};

VkDescriptorPoolCreateInfo poolInfo = {
    .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
    .maxSets       = 256,
    .poolSizeCount = 7, // <-- Passer de 3 à 4
    .pPoolSizes    = poolSizes
};

    if (vkCreateDescriptorPool(v->device, &poolInfo, NULL, &v->descriptorPool) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation DescriptorPool PRINCIPAL\n");
        exit(1);
    }

    // 1. Création d'un DescriptorPool large pour ImGui
    VkDescriptorPoolSize pool_sizes2[] = {
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 100},
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 100 },
        { VK_DESCRIPTOR_TYPE_SAMPLER, 100 }
        
    };

    VkDescriptorPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
        .maxSets = 100,
        .poolSizeCount = 3,
        .pPoolSizes = pool_sizes2
    };

    if (vkCreateDescriptorPool(v->device, &pool_info, NULL, &v->imguiPool) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation DescriptorPool ImGui\n");
        exit(1);
    }

    // 2. Initialisation du backend Vulkan d'ImGui (Dynamic Rendering)
    mg_gui_vk_info gui_info = {
        .instance = v->instance,
        .physical_device = v->carte_graphique,
        .device = v->device,
        .queue_family = v->graphicsQueueFamily,
        .queue = v->graphicsQueue,
        .descriptor_pool = v->imguiPool,
        .swapchain_format = sc->swapchainFormat,
        .image_count = sc->imageCount // Le nombre d'images de ta swapchain
    };

    mg_gui_init_vulkan(&gui_info);
}
//-----------------------------------------------------------------------------
void mg_vulkan_open(void)
{
    mg_vulkan* v = &Vvulkan_Static;
    memset(v, 0, sizeof(mg_vulkan));

    VkApplicationInfo appInfo = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Mon Moteur",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "MG Engine",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_3
    };

    const char *extensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
#ifdef _WIN32
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
#elif defined(__linux__)
        VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME,
#endif
#ifndef NDEBUG
        VK_EXT_DEBUG_UTILS_EXTENSION_NAME, // Indispensable pour nommer les objets Vulkan
#endif
    };

#ifndef NDEBUG
    const char *validationLayers[] = {
        "VK_LAYER_KHRONOS_validation"
    };
#endif
    VkInstanceCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &appInfo,
#ifndef NDEBUG
        .enabledLayerCount = 1,
        .ppEnabledLayerNames = validationLayers,
#else
        .enabledLayerCount = 0,
        .ppEnabledLayerNames = NULL,
#endif
        .enabledExtensionCount = sizeof(extensions) / sizeof(extensions[0]),
        .ppEnabledExtensionNames = extensions
    };

    VkResult res = vkCreateInstance(&createInfo, nullptr, &v->instance);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Echec creation VkInstance: %d\n", res);
        exit(1);
    }
}
//-----------------------------------------------------------------------------
void mg_vulkan_close(void)
{
    mg_vulkan* v = &Vvulkan_Static;

    if (v->device != VK_NULL_HANDLE) {
        // 1. TOUJOURS attendre le GPU en tout premier !
        vkDeviceWaitIdle(v->device);

        // 2. Détruire les ressources liées aux frames, la swapchain et tes objets TV
        mg_frames_destroy(v);
        mg_swapchain_destroy(&Vswapchain_Static);
        // Appelle mg_tv_close(v) ici si ce n'est pas déjà fait juste avant mg_close_vulkan()

        // 3. Détruire ImGui et son DescriptorPool
        if (v->descriptorPool != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(v->device, v->descriptorPool, NULL);
            v->descriptorPool = VK_NULL_HANDLE;
        }
        if (v->imguiPool != VK_NULL_HANDLE) {
            mg_gui_shutdown_vulkan();
            vkDestroyDescriptorPool(v->device, v->imguiPool, NULL);
        }

        // 4. Détruire le CommandPool
        if (v->commandPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(v->device, v->commandPool, NULL);
        }

        // 5. Détruire le VkDevice
        vkDestroyDevice(v->device, NULL);
    }

    // 6. Détruire la surface et l'instance en tout dernier
    if (v->surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(v->instance, v->surface, NULL);
    }
    if (v->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(v->instance, NULL);
    }

    memset(v, 0, sizeof(mg_vulkan));
}
// ============================================================================
// 2. INITIALISATION GPU + DEVICE + COMMAND POOL (INTERNE)
// ============================================================================

void mg_vulkan_set_debug_name(VkDevice device, VkObjectType objectType, uint64_t handle, const char* name) {
    if (handle == 0 || name == NULL) return;

    static PFN_vkSetDebugUtilsObjectNameEXT func = NULL;
    if (func == NULL) {
        func = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetDeviceProcAddr(device, "vkSetDebugUtilsObjectNameEXT");
    }

    if (func != NULL) {
        VkDebugUtilsObjectNameInfoEXT nameInfo = {
            .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
            .objectType = objectType,
            .objectHandle = handle,
            .pObjectName = name
        };
        func(device, &nameInfo);
    }
}

static void mg_vulkan_device_and_pool(mg_vulkan* v)
{
    // A. Sélection du GPU
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(v->instance, &deviceCount, nullptr);
    if (deviceCount == 0) {
        fprintf(stderr, "Aucun GPU Vulkan trouve\n");
        exit(1);
    }

    VkPhysicalDevice *devices = (VkPhysicalDevice*)malloc(sizeof(VkPhysicalDevice) * deviceCount);
    vkEnumeratePhysicalDevices(v->instance, &deviceCount, devices);

    v->carte_graphique = devices[0];
    for (uint32_t i = 0; i < deviceCount; i++) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(devices[i], &props);
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            v->carte_graphique = devices[i];
            break;
        }
    }
    free(devices);

    // B. Recherche de la Graphics + Present Family
    uint32_t queueFamilyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(v->carte_graphique, &queueFamilyCount, nullptr);
    VkQueueFamilyProperties *queueFamilies = (VkQueueFamilyProperties*)malloc(sizeof(VkQueueFamilyProperties) * queueFamilyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(v->carte_graphique, &queueFamilyCount, queueFamilies);

    uint32_t familyIndex = UINT32_MAX;
    for (uint32_t i = 0; i < queueFamilyCount; i++) {
        VkBool32 presentSupport = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(v->carte_graphique, i, v->surface, &presentSupport);

        if ((queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && presentSupport) {
            familyIndex = i;
            break;
        }
    }
    free(queueFamilies);

    if (familyIndex == UINT32_MAX) {
        fprintf(stderr, "Aucune queue compatible graphique + presentation\n");
        exit(1);
    }

    // C. Création du VkDevice (avec Dynamic Rendering + Sync2 de Vulkan 1.3)
    float queuePriority = 1.0f;
    VkDeviceQueueCreateInfo queueCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = familyIndex,
        .queueCount = 1,
        .pQueuePriorities = &queuePriority
    };

    VkPhysicalDeviceVulkan13Features features13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .dynamicRendering = VK_TRUE,
        .synchronization2 = VK_TRUE
    };

    const char *deviceExtensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

    // Zero-initialize all fields to VK_FALSE (0)
    VkPhysicalDeviceFeatures enabledFeatures = {0};
    VkPhysicalDeviceFeatures supportedFeatures;
    vkGetPhysicalDeviceFeatures(v->carte_graphique, &supportedFeatures);

    if (supportedFeatures.fragmentStoresAndAtomics) {
        enabledFeatures.fragmentStoresAndAtomics = VK_TRUE;
    }

    VkDeviceCreateInfo deviceInfo = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features13,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queueCreateInfo,
        .enabledExtensionCount = 1,
        .ppEnabledExtensionNames = deviceExtensions,
        .pEnabledFeatures = &enabledFeatures
    };
    
    if (supportedFeatures.fragmentStoresAndAtomics) {
        enabledFeatures.fragmentStoresAndAtomics = VK_TRUE;
        deviceInfo.pEnabledFeatures = &enabledFeatures;
    }
   

    if (supportedFeatures.fragmentStoresAndAtomics) {
        VkPhysicalDeviceFeatures enabledFeatures = {
            .fragmentStoresAndAtomics = VK_TRUE,
            // ... vos autres features existantes
        };

        VkDeviceCreateInfo deviceCreateInfo = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pEnabledFeatures = &enabledFeatures,
            // ...
        };
    }
    
    VkResult res = vkCreateDevice(v->carte_graphique, &deviceInfo, nullptr, &v->device);
    if(res != VK_SUCCESS) {
         fprintf(stderr, "Echec creation VkDevice: %d\n", res);
        exit(1);
    }

    vkGetDeviceQueue(v->device, familyIndex, 0, &v->graphicsQueue);

    // D. Création du Command Pool
    VkCommandPoolCreateInfo poolInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = familyIndex
    };

    if (vkCreateCommandPool(v->device, &poolInfo, nullptr, &v->commandPool) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation Command Pool\n");
        exit(1);
    }

    v->graphicsQueueFamily = familyIndex;
}
// ============================================================================
// 3. ATTACHEMENT DE LA SURFACE PAR OS
// ============================================================================

#ifdef _WIN32
void mg_vulkan_attach_win32(HWND hwnd)
{
    mg_vulkan* v = mg_get_vulkan();
    VkWin32SurfaceCreateInfoKHR createInfo = {
        .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
        .hwnd = hwnd,
        .hinstance = GetModuleHandle(NULL)
    };
    if (vkCreateWin32SurfaceKHR(v->instance, &createInfo, nullptr, &v->surface) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation surface Win32\n");
        exit(1);
    }
    mg_vulkan_device_and_pool(v);
}
#endif
// ============================================================================
// 4. SWAPCHAIN & FRAME
// ============================================================================

static void mg_swapchain_recreate(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0) return;

    vkDeviceWaitIdle(v->device);

    // On détruit l'ancien depth buffer avant de recréer
    mg_destroy_depth_buffer(v, sc);

    // mg_swapchain_create s'occupe de recycler oldSwapchain ET de recréer le nouveau depth buffer !
    mg_swapchain_create(v, sc, width, height);
}

//-----------------------------------------------------------------------------

void mg_swapchain_create(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height)
{
    sc->device = v->device;

    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(v->carte_graphique, v->surface, &caps);

    if (caps.currentExtent.width != UINT32_MAX) {
        sc->swapchainExtent = caps.currentExtent;
    } else {
        sc->swapchainExtent.width = width;
        sc->swapchainExtent.height = height;
    }

    if (sc->swapchainExtent.width == 0 || sc->swapchainExtent.height == 0) return;

    uint32_t count = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && count > caps.maxImageCount) count = caps.maxImageCount;

    sc->swapchainFormat = VK_FORMAT_B8G8R8A8_UNORM;
    VkSwapchainKHR oldSwapchain = sc->swapchain;

    VkSwapchainCreateInfoKHR createInfo = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = v->surface,
        .minImageCount = count,
        .imageFormat = sc->swapchainFormat,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = sc->swapchainExtent,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
        .oldSwapchain = oldSwapchain
    };

    if (vkCreateSwapchainKHR(v->device, &createInfo, nullptr, &sc->swapchain) != VK_SUCCESS) return;

    if (oldSwapchain != VK_NULL_HANDLE) {
        for (uint32_t i = 0; i < sc->imageCount; i++) {
            vkDestroyImageView(v->device, sc->swapchainImageViews[i], nullptr);
            vkDestroySemaphore(v->device, sc->renderFinishedSems[i], nullptr);
        }
        free(sc->swapchainImageViews);
        free(sc->swapchainImages);
        free(sc->renderFinishedSems);
        vkDestroySwapchainKHR(v->device, oldSwapchain, nullptr);
    }

    vkGetSwapchainImagesKHR(v->device, sc->swapchain, &sc->imageCount, nullptr);
    sc->swapchainImages = malloc(sizeof(VkImage) * sc->imageCount);
    sc->swapchainImageViews = malloc(sizeof(VkImageView) * sc->imageCount);
    sc->renderFinishedSems = malloc(sizeof(VkSemaphore) * sc->imageCount);
    vkGetSwapchainImagesKHR(v->device, sc->swapchain, &sc->imageCount, sc->swapchainImages);

    VkSemaphoreCreateInfo semInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
    };

    for (uint32_t i = 0; i < sc->imageCount; i++) {
        VkImageViewCreateInfo viewInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = sc->swapchainImages[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = sc->swapchainFormat,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        };
        vkCreateImageView(v->device, &viewInfo, nullptr, &sc->swapchainImageViews[i]);
        vkCreateSemaphore(v->device, &semInfo, nullptr, &sc->renderFinishedSems[i]);
    }

    mg_create_depth_buffer(v, sc);
}
//-----------------------------------------------------------------------------
void mg_swapchain_destroy(mg_swapchain* sc)
{
    mg_destroy_depth_buffer(&Vvulkan_Static, sc);
    if (sc->swapchain != VK_NULL_HANDLE) {
        for (uint32_t i = 0; i < sc->imageCount; i++) {
            vkDestroyImageView(sc->device, sc->swapchainImageViews[i], nullptr);
            vkDestroySemaphore(sc->device, sc->renderFinishedSems[i], nullptr);
        }
        free(sc->swapchainImageViews);
        free(sc->swapchainImages);
        free(sc->renderFinishedSems);

        vkDestroySwapchainKHR(sc->device, sc->swapchain, nullptr);
        sc->swapchain = VK_NULL_HANDLE;
    }
}
//-----------------------------------------------------------------------------
void mg_frames_create(mg_vulkan* v) {
    // 1. Allocation des 2 CommandBuffers d'un seul coup
    VkCommandBuffer cmds[MAX_FRAMES_IN_FLIGHT];
    VkCommandBufferAllocateInfo cmdAllocInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = v->commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = MAX_FRAMES_IN_FLIGHT
    };
    vkAllocateCommandBuffers(v->device, &cmdAllocInfo, cmds);

    // 2. Création des Sémaphores et Fences pour chaque frame
    VkSemaphoreCreateInfo semInfo = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fenceInfo = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        // IMPORTANT : SIGNALED dès le départ pour que la 1ère frame ne bloque pas sur vkWaitForFences !
        .flags = VK_FENCE_CREATE_SIGNALED_BIT
    };

    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        v->frames[i].commandBuffer = cmds[i];
        vkCreateSemaphore(v->device, &semInfo, NULL, &v->frames[i].imageAvailableSem);
        vkCreateFence(v->device, &fenceInfo, NULL, &v->frames[i].inFlightFence);
        v->frames[i].pipeline_state = PIPELINE_NONE;
    }
    v->currentFrame = 0;
}
//-----------------------------------------------------------------------------
void mg_frames_destroy(mg_vulkan* v) {
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        if (v->frames[i].inFlightFence)     vkDestroyFence(v->device, v->frames[i].inFlightFence, NULL);
        if (v->frames[i].imageAvailableSem) vkDestroySemaphore(v->device, v->frames[i].imageAvailableSem, NULL);
    }
    // Note : Les CommandBuffers sont automatiquement libérés lors de vkDestroyCommandPool
}

// ============================================================================
// 5. DEPTH BUFFER
// ============================================================================

static uint32_t mg_find_memory_type(VkPhysicalDevice physDevice, uint32_t typeFilter, VkMemoryPropertyFlags properties) {
    VkPhysicalDeviceMemoryProperties memProperties;
    vkGetPhysicalDeviceMemoryProperties(physDevice, &memProperties);

    for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
        if ((typeFilter & (1 << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    return 0; // Ou assert(0 && "Type de mémoire introuvable")
}

void mg_create_depth_buffer(mg_vulkan* v, mg_swapchain* sc) {
    sc->depthFormat = VK_FORMAT_D32_SFLOAT;

    // 1. Création de la VkImage
    VkImageCreateInfo imgInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = sc->depthFormat,
        .extent = { sc->swapchainExtent.width, sc->swapchainExtent.height, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    vkCreateImage(v->device, &imgInfo, NULL, &sc->depthImage);

    // 2. Demander au GPU la taille exacte et l'alignement nécessaires pour cette résolution
    VkMemoryRequirements memRequirements;
    vkGetImageMemoryRequirements(v->device, sc->depthImage, &memRequirements);

    // 3. Allouer la mémoire exacte en VRAM (DEVICE_LOCAL)
    VkMemoryAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = memRequirements.size,
        .memoryTypeIndex = mg_find_memory_type(
            v->carte_graphique,
            memRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        )
    };
    vkAllocateMemory(v->device, &allocInfo, NULL, &sc->depthImageMemory);

    // 4. Lier l'image et la mémoire
    vkBindImageMemory(v->device, sc->depthImage, sc->depthImageMemory, 0);

    // 5. Création de la VkImageView
    VkImageViewCreateInfo viewInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = sc->depthImage,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = sc->depthFormat,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1
        }
    };
    vkCreateImageView(v->device, &viewInfo, NULL, &sc->depthImageView);
}

void mg_destroy_depth_buffer(mg_vulkan* v, mg_swapchain* sc) {
    if (sc->depthImageView) {
        vkDestroyImageView(v->device, sc->depthImageView, NULL);
        sc->depthImageView = VK_NULL_HANDLE;
    }
    if (sc->depthImage) {
        vkDestroyImage(v->device, sc->depthImage, NULL);
        sc->depthImage = VK_NULL_HANDLE;
    }
    if (sc->depthImageMemory) {
        vkFreeMemory(v->device, sc->depthImageMemory, NULL);
        sc->depthImageMemory = VK_NULL_HANDLE;
    }
}

// ============================================================================
// HELPERS
// ============================================================================

static void mg_immediate_submit(mg_vulkan* v, void (*record_fn)(VkCommandBuffer cmd, void* userData), void* userData) {
    VkCommandBufferAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandPool = v->commandPool,
        .commandBufferCount = 1
    };
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(v->device, &allocInfo, &cmd);

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vkBeginCommandBuffer(cmd, &beginInfo);
    
    record_fn(cmd, userData); // Enregistre la copie (Buffer ou Image)
    
    vkEndCommandBuffer(cmd);

    VkCommandBufferSubmitInfo cmdInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = cmd
    };
    VkSubmitInfo2 submitInfo = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &cmdInfo
    };

    vkQueueSubmit2(v->graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
    vkQueueWaitIdle(v->graphicsQueue); // Attente uniquement au chargement initial !

    vkFreeCommandBuffers(v->device, v->commandPool, 1, &cmd);
}
//-----------------------------------------------------------------------------
static void helper_record_buffer_copy(VkCommandBuffer cmd, void* userData) {
    BufferCopyCtx* ctx = (BufferCopyCtx*)userData;
    VkBufferCopy region = { .srcOffset = 0, .dstOffset = 0, .size = ctx->size };
    vkCmdCopyBuffer(cmd, ctx->src, ctx->dst, 1, &region);
}

// Crée un Vertex/Index Buffer en VRAM rapide et y copie les données CPU
bool mg_vram_create_buffer(mg_vulkan* v, const void* data, VkDeviceSize size,
                           VkBufferUsageFlags usage, VkBuffer* outVramBuffer) {
    // 1. Créer le buffer final dans la VRAM rapide (DEVICE_LOCAL)
    if (!mg_heap_create_buffer(&v->vramHeap, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                               outVramBuffer, NULL, NULL)) {
        return false;
    }

    // 2. Créer un buffer temporaire de staging dans le tas partagé CPU->GPU
    VkBuffer stagingBuf;
    void* mapped = NULL;
    // (Note : On utilise un tas de staging dédié aux chargements pour ne pas toucher au frameRing)
    if (!mg_heap_create_buffer(&v->stagingLoadHeap, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                               &stagingBuf, NULL, &mapped)) {
        return false;
    }

    // 3. Copie CPU -> Staging -> VRAM GPU
    memcpy(mapped, data, (size_t)size);

    BufferCopyCtx ctx = { .src = stagingBuf, .dst = *outVramBuffer, .size = size };
    mg_immediate_submit(v, helper_record_buffer_copy, &ctx);

    // 4. Nettoyage immédiat du staging temporaire !
    vkDestroyBuffer(v->device, stagingBuf, NULL);
    mg_heap_reset(&v->stagingLoadHeap);
    return true;
}
//-----------------------------------------------------------------------------
static void helper_record_image_copy(VkCommandBuffer cmd, void* userData) {
    ImageCopyCtx* ctx = (ImageCopyCtx*)userData;

    // A. Transition UNDEFINED -> TRANSFER_DST_OPTIMAL
    VkImageMemoryBarrier2 toTransfer = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .image = ctx->dstImage,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    VkDependencyInfo dep1 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &toTransfer };
    vkCmdPipelineBarrier2(cmd, &dep1);

    // B. Copie Staging Buffer -> Texture VRAM
    VkBufferImageCopy region = {
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageExtent = { ctx->width, ctx->height, 1 }
    };
    vkCmdCopyBufferToImage(cmd, ctx->srcBuffer, ctx->dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    // C. Transition TRANSFER_DST_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL
    VkImageMemoryBarrier2 toShader = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .image = ctx->dstImage,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    VkDependencyInfo dep2 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &toShader };
    vkCmdPipelineBarrier2(cmd, &dep2);
}
//-----------------------------------------------------------------------------
bool mg_vram_create_texture(mg_vulkan* v, const void* rgbaPixels, uint32_t width, uint32_t height,
                            VkImage* outImage, VkImageView* outView) {
    VkDeviceSize size = (VkDeviceSize)width * height * 4;

    // 1. Créer la VkImage et l'attacher à vramHeap (DEVICE_LOCAL)
    VkImageCreateInfo imgInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { width, height, 1 },
        .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    if (vkCreateImage(v->device, &imgInfo, NULL, outImage) != VK_SUCCESS) return false;
    if (!mg_heap_bind_image(&v->vramHeap, *outImage, NULL)) return false;

    // 2. Upload via stagingLoadHeap
    VkBuffer stagingBuf;
    void* mapped = NULL;
    if (!mg_heap_create_buffer(&v->stagingLoadHeap, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                               &stagingBuf, NULL, &mapped)) return false;

    memcpy(mapped, rgbaPixels, (size_t)size);

    ImageCopyCtx ctx = { .srcBuffer = stagingBuf, .dstImage = *outImage, .width = width, .height = height };
    mg_immediate_submit(v, helper_record_image_copy, &ctx);

    vkDestroyBuffer(v->device, stagingBuf, NULL);
    mg_heap_reset(&v->stagingLoadHeap);

    // 3. Créer l'ImageView prête à être donnée à mg_layout_slot !
    VkImageViewCreateInfo viewInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = *outImage,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    return vkCreateImageView(v->device, &viewInfo, NULL, outView) == VK_SUCCESS;
}

// ============================================================================
// SHADERS
// ============================================================================
//-----------------------------------------------------------------------------
// Helper pour charger un fichier .spv
static VkShaderModule load_shader_module(VkDevice device, const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "Shader introuvable : %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    size_t size = ftell(f);
    rewind(f);
    uint32_t* code = (uint32_t*)malloc(size);
    fread(code, 1, size, f);
    fclose(f);

    VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = size,
        .pCode = code
    };
    VkShaderModule mod;
    vkCreateShaderModule(device, &info, NULL, &mod);
    free(code);
    return mod;
}
//-----------------------------------------------------------------------------
bool mg_load_shader_source(const char* filepath, char* outBuffer, size_t bufferSize) {
    if (!filepath || !outBuffer || bufferSize == 0) {
        return false;
    }

    FILE* file = fopen(filepath, "rb"); // "rb" évite les décalages de taille avec les \r\n sous Windows
    if (!file) {
        outBuffer[0] = '\0';
        return false;
    }

    // Mesurer la taille du fichier
    fseek(file, 0, SEEK_END);
    long fileSize = ftell(file);
    rewind(file);

    if (fileSize < 0) {
        fclose(file);
        outBuffer[0] = '\0';
        return false;
    }

    // Tronquer proprement si le fichier dépasse la capacité de liveFragSource
    size_t toRead = (size_t)fileSize;
    if (toRead >= bufferSize) {
        toRead = bufferSize - 1;
    }

    size_t bytesRead = fread(outBuffer, 1, toRead, file);
    outBuffer[bytesRead] = '\0'; // Indispensable pour ImGui::InputTextMultiline

    fclose(file);
    return true;
}
//-----------------------------------------------------------------------------
#include <shaderc/shaderc.h>

static VkShaderModule compile_glsl_live(VkDevice device, const char* source, shaderc_shader_kind kind, const char* name) {
    shaderc_compiler_t compiler = shaderc_compiler_initialize();
    shaderc_compile_options_t options = shaderc_compile_options_initialize();
    
    // Optionnel : optimiser les performances du shader
    shaderc_compile_options_set_optimization_level(options, shaderc_optimization_level_performance);

    // Compilation directe de la chaîne GLSL vers SPIR-V en mémoire
    shaderc_compilation_result_t result = shaderc_compile_into_spv(
        compiler,
        source,
        strlen(source),
        kind, // shaderc_vertex_shader ou shaderc_fragment_shader
        name,
        "main",
        options
    );

    if (shaderc_result_get_compilation_status(result) != shaderc_compilation_status_success) {
        fprintf(stderr, "Erreur shader (%s) :\n%s\n", name, shaderc_result_get_error_message(result));
        shaderc_result_release(result);
        shaderc_compile_options_release(options);
        shaderc_compiler_release(compiler);
        return VK_NULL_HANDLE;
    }

    // Création immédiate du VkShaderModule à partir du buffer mémoire
    VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = shaderc_result_get_length(result),
        .pCode = (const uint32_t*)shaderc_result_get_bytes(result)
    };

    VkShaderModule mod = VK_NULL_HANDLE;
    vkCreateShaderModule(device, &info, NULL, &mod);

    // Nettoyage mémoire du compilateur
    shaderc_result_release(result);
    shaderc_compile_options_release(options);
    shaderc_compiler_release(compiler);

    return mod;
}

//VkShaderModule vertMod = compile_glsl_live(v->device, vert_src, shaderc_vertex_shader, "quad.vert");
//VkShaderModule fragMod = compile_glsl_live(v->device, frag_src, shaderc_fragment_shader, "quad.frag");

// ============================================================================
// DEMO
// ============================================================================

void mg_tv_init(mg_vulkan* v, VkFormat swapchainFormat);
void mg_tv_close(mg_vulkan* v);

void mg_vulkan_startup(uint32_t w,uint32_t h)
{
    mg_vulkan* v = &Vvulkan_Static;
    mg_swapchain_create(v,&Vswapchain_Static,w,h);
    mg_init_imgui_vulkan(v, &Vswapchain_Static);
    mg_frames_create(v);
    mg_tv_init(v, Vswapchain_Static.swapchainFormat);
}

void mg_vulkan_ending(void)
{
    mg_vulkan* v = &Vvulkan_Static;
    mg_tv_close(v);
}

sn_Interface *pinterface;

typedef struct QuadPushConstants{
    float pos[2];   // wfX, wfY
    float scale[2]; // aspectH, aspectV
} QuadPushConstants;

typedef struct ObjectPushConstants{
    float model[16];    // offset 0  (64 octets) -> mat4 model
    float color[4];     // offset 64 (16 octets) -> vec4 color
    float params[8];    // offset 80 (32 octets) -> float params[8]
    float extra[4];     // offset 112 (16 octets) -> vec4 extra
} ObjectPushConstants;  // Total : 128 octets exacts

bool mg_init_3d_demo(mg_vulkan* v, mg_swapchain* sc);
void mg_tv_init(mg_vulkan* v, VkFormat swapchainFormat) {
    
    
    
    // 1. Initialisation des 4 tas mémoire GPU
    mg_heap_init(&v->vramBufferHeap, v->carte_graphique, v->device, 32 * 1024 * 1024, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    mg_heap_init_for_textures(&v->vramTextureHeap, v->carte_graphique, v->device, 256ULL * 1024ULL * 1024ULL);
    mg_heap_init_for_depth(&v->swapchainDepthHeap, v->carte_graphique, v->device, 128 * 1024 * 1024);
    mg_heap_init(&v->uploadHeap, v->carte_graphique, v->device, 16 * 1024 * 1024,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    // 2. Initialisation du Ring Buffer par frame (16 Mo = 8 Mo par frame)
    mg_ring_init(&v->frameRing, v->carte_graphique, &v->uploadHeap, 16 * 1024 * 1024);

    // 3. Création de la texture TV 320x200 dans vramTextureHeap
    VkImageCreateInfo imgInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { TV_WIDTH, TV_HEIGHT, 1 },
        .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    vkCreateImage(v->device, &imgInfo, NULL, &v->tvImage);
    mg_heap_bind_image(&v->vramTextureHeap, v->tvImage, NULL);

    VkImageViewCreateInfo viewInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = v->tvImage,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCreateImageView(v->device, &viewInfo, NULL, &v->tvImageView);

    // Sampler NEAREST pour des pixels 8-bits bien nets !
    VkSamplerCreateInfo samplerInfo = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST,
        .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    vkCreateSampler(v->device, &samplerInfo, NULL, &v->tvSampler);

    // 4. Création du Layout (1 Texture 2D + 16 octets de Push Constants)
    mg_layout_slot tvSlots[] = {
        {
            .binding = 0,
            .type = MG_SLOT_TEXTURE_2D,
            .stages = VK_SHADER_STAGE_FRAGMENT_BIT,
            .imageView = v->tvImageView,
            .sampler = v->tvSampler
        }
    };
    mg_layout_build(v->device, v->imguiPool, &v->frameRing, tvSlots, 1,
                    sizeof(QuadPushConstants), VK_SHADER_STAGE_VERTEX_BIT, &v->tvLayout);

    // 5. Compilation des shaders et création du Pipeline TV
    VkShaderModule vertMod = load_shader_module(v->device, "quad.vert.spv");
    VkShaderModule fragMod = load_shader_module(v->device, "quad.frag.spv");

    mg_pipeline_desc pipeDesc = {
        .layout = &v->tvLayout,
        .vertShader = vertMod,
        .fragShader = fragMod,
        .cullMode = VK_CULL_MODE_NONE,
        .colorFormat = swapchainFormat,
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .enableBlend = true
    };
    v->pipelines[0] = mg_pipeline_create(v->device, &pipeDesc ,VK_NULL_HANDLE);

    vkDestroyShaderModule(v->device, fragMod, NULL);
    vkDestroyShaderModule(v->device, vertMod, NULL);

    if (!mg_load_shader_source("shaders/tv.frag", v->liveFragSource, sizeof(v->liveFragSource))) {
    // Fallback par défaut si le fichier n'existe pas encore
    snprintf(v->liveFragSource, sizeof(v->liveFragSource),
        "#version 450\n"
        "layout(location = 0) in vec2 vUV;\n"
        "layout(location = 0) out vec4 outColor;\n"
        "layout(set = 0, binding = 0) uniform sampler2D uTex;\n"
        "void main() {\n"
        "    outColor = texture(uTex, vUV);\n"
        "}\n"
    );
    }

    mg_init_3d_demo(v,&Vswapchain_Static);
}

void mg_destroy_3d_demo(mg_vulkan* v);
void mg_tv_close(mg_vulkan* v)
{
    mg_destroy_3d_demo(v);
    
    if (!v || v->device == VK_NULL_HANDLE) return;

    vkDeviceWaitIdle(v->device);
    
    if (v->dead_pipeline != VK_NULL_HANDLE) {
    vkDestroyPipeline(v->device, v->dead_pipeline, NULL);
    v->dead_pipeline = VK_NULL_HANDLE;
}
    // 1. Détruire le pipeline et son layout
    if (v->pipelines[0] != VK_NULL_HANDLE) vkDestroyPipeline(v->device, v->pipelines[0], NULL);
    mg_layout_destroy(v->device, &v->tvLayout);
    v->pipelines[0]  = VK_NULL_HANDLE;
    
    // 2. Détruire le sampler, l'imageView et l'image TV
    if (v->tvSampler != VK_NULL_HANDLE)   vkDestroySampler(v->device, v->tvSampler, NULL);
    if (v->tvImageView != VK_NULL_HANDLE) vkDestroyImageView(v->device, v->tvImageView, NULL);
    if (v->tvImage != VK_NULL_HANDLE)     vkDestroyImage(v->device, v->tvImage, NULL);

    // 3. Détruire le buffer du Frame Ring AVANT de libérer uploadHeap !
    mg_ring_destroy(&v->frameRing, v->device);

    // 4. Libérer tous les tas mémoire GPU (vkFreeMemory)
    mg_heap_destroy(&v->vramBufferHeap);
    mg_heap_destroy(&v->vramTextureHeap);
    mg_heap_destroy(&v->swapchainDepthHeap);
    mg_heap_destroy(&v->uploadHeap);

    
    v->tvSampler   = VK_NULL_HANDLE;
    v->tvImageView = VK_NULL_HANDLE;
    v->tvImage     = VK_NULL_HANDLE;
}

VkShaderModule mg_compile_glsl_module(
    VkDevice device,
    const char* sourceCode,
    shaderc_shader_kind kind, // shaderc_fragment_shader ou shaderc_vertex_shader
    char* errorOut,
    size_t errorOutSize)
{
    shaderc_compiler_t compiler = shaderc_compiler_initialize();
    shaderc_compile_options_t options = shaderc_compile_options_initialize();
    shaderc_compile_options_set_optimization_level(options, shaderc_optimization_level_performance);

    shaderc_compilation_result_t result = shaderc_compile_into_spv(
        compiler, sourceCode, strlen(sourceCode), kind, "live_shader.frag", "main", options
    );

    VkShaderModule module = VK_NULL_HANDLE;
    if (shaderc_result_get_compilation_status(result) != shaderc_compilation_status_success) {
        if (errorOut && errorOutSize > 0) {
            snprintf(errorOut, errorOutSize, "%s", shaderc_result_get_error_message(result));
        }
    } else {
        if (errorOut && errorOutSize > 0) errorOut[0] = '\0';

        VkShaderModuleCreateInfo createInfo = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = shaderc_result_get_length(result),
            .pCode = (const uint32_t*)shaderc_result_get_bytes(result)
        };
        vkCreateShaderModule(device, &createInfo, NULL, &module);
    }

    shaderc_result_release(result);
    shaderc_compile_options_release(options);
    shaderc_compiler_release(compiler);
    return module;
}

bool mg_cant_compile(mg_vulkan* v){
     for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            if(v->frames[i].pipeline_state != PIPELINE_USED)return true;
        }
        return false;
}

VkShaderModule mg_shader_load(const char *path,shaderc_shader_kind kind) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size < 0) {
        fclose(f);
        return NULL;
    }

    char *buf = malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t read = fread(buf, 1, (size_t)size, f);
    buf[read] = '\0';
    fclose(f);

    
    VkShaderModule shad = mg_compile_glsl_module(Vvulkan_Static.device,buf,kind,Vvulkan_Static.err,sizeof(Vvulkan_Static.err));
    free(buf);
    return shad;
}


/*bool mg_init_3d_demo(mg_vulkan* v, mg_swapchain* sc) {
    
    
    
    mg_pga_camera_init(&v->cam3D, 0.0f, 0.5f, 2.5f);
    
    // 1. Créer les heaps (4 Mo pour les meshes HOST_VISIBLE, 16 Mo pour le Depth Buffer)
    mg_heap_init(&v->meshHeap, v->carte_graphique, v->device, 64 * 1024 * 1024,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    
    //mg_mesh_load_scene(&v->meshHeap, "models/sponza.gltf", &v->sponzaParts, &v->sponzaCount);
    mg_scene_load(&v->meshHeap, "models/sponza.gltf", &v->sponza);


    // 1. Allouer vramTextureHeap avec la taille calculée + marge pour les 3 textures 1x1
    VkDeviceSize totalHeapSize = v->sponza.totalTextureBytes + (1024 * 1024);
    mg_heap_init_for_textures(&v->vramTextureHeap, v->carte_graphique, v->device, totalHeapSize);

    // 2. Créer tes 3 textures 1x1 par défaut (white, normal, orm)
    uint8_t whiteRGBA[4]  = { 255, 255, 255, 255 };
    uint8_t normalRGBA[4] = { 128, 128, 255, 255 };
    uint8_t ormRGBA[4]    = { 255, 255, 0,   255 };
    mg_texture_create_1x1(&v->vramTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, whiteRGBA,  VK_FORMAT_R8G8B8A8_SRGB,  &v->defaultWhiteTex);
    mg_texture_create_1x1(&v->vramTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, normalRGBA, VK_FORMAT_R8G8B8A8_UNORM, &v->defaultNormalTex);
    mg_texture_create_1x1(&v->vramTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, ormRGBA,    VK_FORMAT_R8G8B8A8_UNORM, &v->defaultOrmTex);

    // 3. Uploader toutes les textures KTX de Sponza en batch
    mg_scene_upload_textures(&v->vramTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, &v->sponza, &v->sponzaTextures);

    // 4. Créer le tableau des mg_material (Set 1) pour Sponza
    // (Assure-toi que v->imguiPool ou un descriptorPool dédié a assez de slots COMBINED_IMAGE_SAMPLER !)
    v->sponzaMaterialCount = v->sponza.materialCount;
    v->sponzaMaterials = calloc(v->sponzaMaterialCount, sizeof(mg_material));

    for (uint32_t m = 0; m < v->sponzaMaterialCount; m++) {
        const mg_cpu_material* cpuMat = &v->sponza.materials[m];

        // Choisir la texture ou le fallback 1x1
        const mg_texture* baseTex = (cpuMat->baseColorTexIndex >= 0 && v->sponzaTextures[cpuMat->baseColorTexIndex].view)
            ? &v->sponzaTextures[cpuMat->baseColorTexIndex] : &v->defaultWhiteTex;
        const mg_texture* normTex = (cpuMat->normalTexIndex >= 0 && v->sponzaTextures[cpuMat->normalTexIndex].view)
            ? &v->sponzaTextures[cpuMat->normalTexIndex] : &v->defaultNormalTex;
        const mg_texture* ormTex  = (cpuMat->ormTexIndex >= 0 && v->sponzaTextures[cpuMat->ormTexIndex].view)
            ? &v->sponzaTextures[cpuMat->ormTexIndex] : &v->defaultOrmTex;

        // Écrire les 3 bindings du Set 1 (avec ton helper existant mg_material_create !)
        mg_binding_write matWrites[3] = {
            { .binding = 0, .type = MG_SLOT_TEXTURE_2D, .imageView = baseTex->view, .sampler = baseTex->sampler },
            { .binding = 1, .type = MG_SLOT_TEXTURE_2D, .imageView = normTex->view, .sampler = normTex->sampler },
            { .binding = 2, .type = MG_SLOT_TEXTURE_2D, .imageView = ormTex->view,  .sampler = ormTex->sampler }
        };

        mg_material_create(v->device, v->imguiPool, cpuMat->name, v->pipelines[PIPELINE_FINAL], &v->sig3D, matWrites, 3, &v->sponzaMaterials[m]);
    }

        // 5. Libérer la RAM CPU des KTX et matériaux temporaires
        mg_scene_free_cpu_data(&v->sponza);

    // 3. Générer le cube 3D
    mg_mesh_load_gltf(&v->meshHeap, "models/Suzanne.glb", &v->cubeMesh);

    // 4. Créer la Signature 3D (Set 0 = Global UBO dynamique, Set 1 = Texture Albedo)
   
    mg_set_binding_desc set0Desc = { .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, .stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT };
    mg_set_binding_desc set1Desc = { .binding = 0, .type = MG_SLOT_TEXTURE_2D,  .stages = VK_SHADER_STAGE_FRAGMENT_BIT };
    mg_create_set_layout(v->device, &set0Desc, 1, &v->sets[0]);
    mg_create_set_layout(v->device, &set1Desc, 1, &v->sets[1]);

    mg_create_pipelayout(v->device, v->sets, 2, sizeof(mg_object_push_constants),
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, &v->sig3D);

    // Instancier Set 0 (lié à v->frameRing)
    mg_binding_write globalWrite = { .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, .range = sizeof(mg_global_frame_ubo) };
    v->globalSet = mg_descriptor_create(v->device, v->imguiPool, &v->frameRing, v->sets, &globalWrite, 1);

    // 5. Compiler les shaders 3D avec shaderc et créer le Pipeline 3D Opaque en 5 lignes !
    char srcVert[8192], srcFrag[8192], err[1024];
    mg_load_shader_source("shaders/mesh3d.vert", srcVert, sizeof(srcVert));
    mg_load_shader_source("shaders/mesh3d.frag", srcFrag, sizeof(srcFrag));

    VkShaderModule vertMod = mg_compile_glsl_module(v->device, srcVert, shaderc_vertex_shader, err, sizeof(err));
    VkShaderModule fragMod = mg_compile_glsl_module(v->device, srcFrag, shaderc_fragment_shader, err, sizeof(err));

    VkVertexInputBindingDescription vBind;
    VkVertexInputAttributeDescription vAttrs[3];
    mg_vertex_3d_get_layout(&vBind, vAttrs);

    mg_pipeline_desc pipeDesc = {
        .preset = MG_PIPE_PRESET_3D_OPAQUE,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .signature = &v->sig3D,
        .vertShader = vertMod,
        .fragShader = fragMod,
        .colorFormat = sc->swapchainFormat,
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .vertexBindings = &vBind,
        .vertexBindingCount = 1,
        .vertexAttributes = vAttrs,
        .vertexAttributeCount = 3
    };
    v->pipelines[PIPELINE_FINAL] = mg_pipeline_create(v->device, &pipeDesc);
    vkDestroyShaderModule(v->device, vertMod, NULL);
    vkDestroyShaderModule(v->device, fragMod, NULL);

    // 6. Créer le Matériau du cube (on lui passe la vue et le sampler de ta mire TV !)
    mg_binding_write matWrite = {
        .binding = 0, .type = MG_SLOT_TEXTURE_2D,
        .imageView = v->tvImageView, .sampler = v->tvSampler // Adapte avec les noms exacts de ta vue/sampler TV
    };
    mg_material_create(v->device, v->imguiPool, "CubeMire", v->pipelines[PIPELINE_FINAL], &v->sig3D, &matWrite, 1, &v->cubeMaterial);

    VkShaderModule gridVertMod = mg_shader_load("shaders/grid.vert", shaderc_vertex_shader);
    VkShaderModule gridFragMod = mg_shader_load("shaders/grid.frag", shaderc_fragment_shader);
    
    // 2. Décrire le pipeline de la grille avec la MÊME signature (&v->sig3D)
    mg_pipeline_desc gridDesc = {
        .preset = MG_PIPE_PRESET_3D_ALPHA, // (ou MG_PIPE_PRESET_3D_OPAQUE si transparent n'existe pas)
        .cullMode = VK_CULL_MODE_NONE,
        .signature = &v->sig3D,
        .vertShader = gridVertMod,
        .fragShader = gridFragMod,
        .colorFormat = sc->swapchainFormat,
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .vertexBindings = NULL,
        .vertexBindingCount = 0,
        .vertexAttributes = NULL,
        .vertexAttributeCount = 0
    };

    v->pipelines[1] = mg_pipeline_create(v->device, &gridDesc);
    
    
    vkDestroyShaderModule(v->device, gridVertMod, NULL);
    vkDestroyShaderModule(v->device, gridFragMod, NULL);

    return true;
}*/
/*VkShaderModule mg_shader_load_and_compile(const char* filepath, shaderc_shader_kind kind) {
    char srcVert[32768], err[1024];
    mg_load_shader_source(filepath, srcVert, sizeof(srcVert));
    mg_vulkan *v = mg_get_vulkan();
    VkShaderModule vertMod = mg_compile_glsl_module(v->device, srcVert, kind, err, sizeof(err));
    if(vertMod)return vertMod;
    if (vertMod == VK_NULL_HANDLE) printf("ERREUR COMPILATION SHADER \"%s\": %s\n",filepath, err);
    exit(1);
}*/

void mg_trigger_shader_compile(mg_vulkan* v,uint32_t pslot) {
    
    if(mg_cant_compile(v))return;

    if(v->dead_pipeline)
    {
        vkDestroyPipeline(v->device, v->dead_pipeline, NULL);
        v->dead_pipeline = VK_NULL_HANDLE;
    }
 
    VkShaderModule newFrag = mg_compile_glsl_module(
        v->device, v->liveFragSource, shaderc_fragment_shader,
        v->liveShaderError, sizeof(v->liveShaderError)
    );
        
    if (newFrag == VK_NULL_HANDLE) return; // Erreur affichée dans ImGui, l'ancien pipeline reste actif

    VkShaderModule vertMod = load_shader_module(v->device, "quad.vert.spv");
    mg_pipeline_desc pipeDesc = {
        .layout = &v->tvLayout,
        .vertShader = vertMod,
        .fragShader = newFrag,
        .colorFormat = Vswapchain_Static.swapchainFormat,
        .enableBlend = true
    };

    VkPipeline newPipe = mg_pipeline_create(v->device, &pipeDesc,VK_NULL_HANDLE);
    vkDestroyShaderModule(v->device, vertMod, NULL);
    vkDestroyShaderModule(v->device, newFrag, NULL);

    if (newPipe != VK_NULL_HANDLE) {
        v->dead_pipeline = v->pipelines[pslot];
        v->pipelines[pslot] = newPipe;
        for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            v->frames[i].pipeline_state = PIPELINE_LIST_MODIFIED;
        }
    }
}

#define SHADOW_MAP_SIZE 4096
void mg_init_voxel_descriptors(mg_vulkan* v);

static void cmd_voxel_barrier(
    VkCommandBuffer cmd,
    VkImage image,
    uint32_t baseMip, uint32_t mipCount,
    VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
    VkImageLayout oldLayout, VkImageLayout newLayout);
    
static void helper_init_voxel_layouts(VkCommandBuffer cmd, void* userData) {
mg_vulkan* v = (mg_vulkan*)userData;

// 1. Passer voxelRadiance[0] et [1] de UNDEFINED -> SHADER_READ_ONLY_OPTIMAL
//    (indispensable pour que voxelRadiance[prev] soit valide dès la frame 0)
for (int i = 0; i < 2; i++) {
    cmd_voxel_barrier(cmd, v->voxelRadiance.voxelRadiance[i].image, 0, VOXEL_MIP_LEVELS,
        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        VK_ACCESS_2_SHADER_READ_BIT,
        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// 2. Passer v->tvImage de UNDEFINED -> SHADER_READ_ONLY_OPTIMAL
//    (au cas où g_tv_vram.dirty est false à la première frame)
cmd_voxel_barrier(cmd, v->tvImage, 0, 1,
    VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
    VK_ACCESS_2_SHADER_READ_BIT,
    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);


}

bool mg_init_3d_demo(mg_vulkan* v, mg_swapchain* sc) {
    
            mg_pga_camera_init(&v->cam3D, 0.0f, 0.5f, 2.5f);
            // 1. VkImage Depth 2048x2048 (écrite par la shadow pass, lue par le fragment shader)
            VkImageCreateInfo shadowImgInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                .imageType = VK_IMAGE_TYPE_2D,
                .format = VK_FORMAT_D32_SFLOAT,
                .extent = { SHADOW_MAP_SIZE, SHADOW_MAP_SIZE, 1 },
                .mipLevels = 1,
                .arrayLayers = 1,
                .samples = VK_SAMPLE_COUNT_1_BIT,
                .tiling = VK_IMAGE_TILING_OPTIMAL,
                .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
            };
            vkCreateImage(v->device, &shadowImgInfo, NULL, &sc->shadowImage);
            mg_heap_bind_image(&v->swapchainDepthHeap, sc->shadowImage, NULL);

            // 2. VkImageView (Aspect Depth uniquement)
            VkImageViewCreateInfo shadowViewInfo = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .image = sc->shadowImage,
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = VK_FORMAT_D32_SFLOAT,
                .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }
            };
            vkCreateImageView(v->device, &shadowViewInfo, NULL, &sc->shadowImageView);

            // 3. VkSampler avec comparaison matérielle PCF (pour sampler2DShadow)
            VkSamplerCreateInfo shadowSamplerInfo = {
                .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                .magFilter = VK_FILTER_LINEAR,
                .minFilter = VK_FILTER_LINEAR,
                .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
                .compareEnable = VK_TRUE,
                .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
                .minLod = 0.0f,
                .maxLod = 1.0f
            };
            vkCreateSampler(v->device, &shadowSamplerInfo, NULL, &sc->shadowSampler);

#define TEST_MG    
#ifdef TEST_MG
    VkVertexInputBindingDescription vBind;
    VkVertexInputAttributeDescription vAttrs[3];
    mg_vertex_3d_get_layout(&vBind, vAttrs);
    mg_pipe_decl_vertex(&vBind,vAttrs,3);
    
    mg_pipe_new(sc->swapchainFormat,VK_FORMAT_D32_SFLOAT);
    mg_pipe_depth_test(VK_TRUE,VK_TRUE);
    
    mg_pipe_decl_io_clr();
    mg_pipe_decl_io(0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    
    mg_pipe_decl_io(1, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
    mg_pipe_decl_io(1, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
    mg_pipe_decl_io(1, 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
    
    mg_pipe_decl_io(2, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
    mg_pipe_decl_io(2, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
    
    mg_pipe_layout(sizeof(mg_object_push_constants),VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
    
    VkShaderModule vertMod = mg_shader_load("shaders/sponza.vert",shaderc_vertex_shader);
    VkShaderModule fragMod = mg_shader_load("shaders/sponza.frag",shaderc_fragment_shader);
    
    v->pipelines[PIPELINE_FINAL] = mg_pipe_create(vertMod,fragMod);
    mg_pipe_blend(VK_TRUE);
    v->pipelines[PIPELINE_ALPHA] = mg_pipe_create(vertMod,fragMod);
    
    vkDestroyShaderModule(v->device, vertMod, NULL);
    vkDestroyShaderModule(v->device, fragMod, NULL);

    v->sig3D.pipelineLayout = mg_layout();
    
    v->globalSet = mg_pipe_set_ubo(0,0,v->descriptorPool,v->frameRing.buffer,sizeof(mg_global_frame_ubo));
    v->sets[0].handle = mg_descriptor_layout(0);
    v->sets[1].handle = mg_descriptor_layout(1);
    v->sets[2].handle = mg_descriptor_layout(2);
    v->sig3D.sets[0].handle = mg_descriptor_layout(0);
    v->sig3D.sets[1].handle = mg_descriptor_layout(1);
    v->sig3D.sets[2].handle = mg_descriptor_layout(2);
    v->sig3D.setCount = 3;

    mg_pipe_decl_vertex(NULL,NULL,0);
    mg_pipe_cull(VK_CULL_MODE_NONE);
    v->pipelines[PIPELINE_GRID] = mg_pipe_create_src("shaders/grid.vert","shaders/grid.frag");
#endif
    // =========================================================================
    // 1. SIGNATURE & LAYOUTS (En tout premier !)
    // =========================================================================
#ifndef TEST_MG    
    mg_set_binding_desc set0Desc = { 
        .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, 
        .stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT 
    };
    
    mg_create_set_layout(v->device, &set0Desc, 1, &v->sets[0]);

    // Set 1 unifié à 3 textures PBR (BaseColor, Normal, ORM)
    mg_set_binding_desc set1Descs[3] = {
        { .binding = 0, .type = MG_SLOT_TEXTURE_2D, .stages = VK_SHADER_STAGE_FRAGMENT_BIT },
        { .binding = 1, .type = MG_SLOT_TEXTURE_2D, .stages = VK_SHADER_STAGE_FRAGMENT_BIT },
        { .binding = 2, .type = MG_SLOT_TEXTURE_2D, .stages = VK_SHADER_STAGE_FRAGMENT_BIT }
    };

    mg_create_set_layout(v->device, set1Descs, 3, &v->sets[1]);

    // Set 2 : Shadow Map (1 texture depth comparée)
        mg_set_binding_desc set2Descs[2] = {
            { .binding = 0, .type    = MG_SLOT_TEXTURE_2D, .stages  = VK_SHADER_STAGE_FRAGMENT_BIT },
            { .binding = 1, .type    = MG_SLOT_TEXTURE_2D, .stages  = VK_SHADER_STAGE_FRAGMENT_BIT }
    };
    
    mg_create_set_layout(v->device, set2Descs, 2, &v->sets[2]);

    mg_create_pipelayout(v->device, v->sets, 3, sizeof(mg_object_push_constants),
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, &v->sig3D);

    // Instancier Set 0 (Global UBO dynamique lié à v->frameRing)
    mg_binding_write globalWrite = { .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, .range = sizeof(mg_global_frame_ubo) };
    v->globalSet = mg_descriptor_create(v->device, v->descriptorPool, &v->frameRing, v->sets, &globalWrite, 1);
    // Instancier Set 0 (Global UBO dynamique lié à v->frameRing)
#endif
    // =========================================================================
    // 2. PIPELINES (3D Opaque & Grille)
    // =========================================================================
    
    //PIPELINE DU MODELE

    char srcVert[32768], srcFrag[32768], err[1024];
#ifndef TEST_MG    
    VkShaderModule vertMod = mg_shader_load_and_compile("shaders/sponza.vert",shaderc_vertex_shader);
    VkShaderModule fragMod = mg_shader_load_and_compile("shaders/sponza.frag",shaderc_fragment_shader);

    VkVertexInputBindingDescription vBind;
    VkVertexInputAttributeDescription vAttrs[3];
    mg_vertex_3d_get_layout(&vBind, vAttrs);

    mg_pipeline_desc pipeDesc = {
        .preset = MG_PIPE_PRESET_3D_OPAQUE,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .signature = &v->sig3D,
        .vertShader = vertMod,
        .fragShader = fragMod,
        .colorFormat = sc->swapchainFormat,
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .vertexBindings = &vBind,
        .vertexBindingCount = 1,
        .vertexAttributes = vAttrs,
        .vertexAttributeCount = 3,
        .shadowlike = false
    };
    v->pipelines[PIPELINE_FINAL] = mg_pipeline_create(v->device, &pipeDesc,VK_NULL_HANDLE);
    pipeDesc.preset = MG_PIPE_PRESET_3D_ALPHA;
    v->pipelines[PIPELINE_ALPHA] = mg_pipeline_create(v->device, &pipeDesc,VK_NULL_HANDLE);

    vkDestroyShaderModule(v->device, vertMod, NULL);
    vkDestroyShaderModule(v->device, fragMod, NULL);
#endif
#ifndef TEST_MG    
    //PIPELINE DE LA GRILLE

    VkShaderModule gridVertMod = mg_shader_load("shaders/grid.vert", shaderc_vertex_shader);
    VkShaderModule gridFragMod = mg_shader_load("shaders/grid.frag", shaderc_fragment_shader);
    
    mg_pipeline_desc gridDesc = {
        .preset = MG_PIPE_PRESET_3D_ALPHA,
        .cullMode = VK_CULL_MODE_NONE,
        .signature = &v->sig3D,
        .vertShader = gridVertMod,
        .fragShader = gridFragMod,
        .colorFormat = sc->swapchainFormat,
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .vertexBindings = NULL,
        .vertexBindingCount = 0,
        .vertexAttributes = NULL,
        .vertexAttributeCount = 0
    };
    v->pipelines[PIPELINE_GRID] = mg_pipeline_create(v->device, &gridDesc,VK_NULL_HANDLE);
    vkDestroyShaderModule(v->device, gridVertMod, NULL);
    vkDestroyShaderModule(v->device, gridFragMod, NULL);
#endif

    mg_load_shader_source("shaders/shadow.vert", srcVert, sizeof(srcVert));
    VkShaderModule shadowVertMod = mg_compile_glsl_module(v->device, srcVert, shaderc_vertex_shader, err, sizeof(err));
    if (shadowVertMod == VK_NULL_HANDLE) printf("[SHADOW VERT ERR] %s\n", err);

    mg_pipeline_desc shadowPipeDesc = {
        .preset = MG_PIPE_PRESET_3D_OPAQUE,
        .cullMode = VK_CULL_MODE_FRONT_BIT, // Élimine le shadow acne sur les surfaces éclairées
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .signature = &v->sig3D,
        .vertShader = shadowVertMod,
        .fragShader = VK_NULL_HANDLE,      // Depth-only pass : aucun fragment shader nécessaire !
        .colorFormat = VK_FORMAT_UNDEFINED, // 0 color attachment en Dynamic Rendering
        .depthFormat = VK_FORMAT_D32_SFLOAT,
        .vertexBindings = &vBind,
        .vertexBindingCount = 1,
        .vertexAttributes = vAttrs,
        .vertexAttributeCount = 3,
        .shadowlike = true
    };
    v->pipelines[PIPELINE_SHADOWMAP] = mg_pipeline_create(v->device, &shadowPipeDesc,VK_NULL_HANDLE);
    vkDestroyShaderModule(v->device, shadowVertMod, NULL);

    //PIPELINE DE LA SHADOW MAP ALPHA
    VkShaderModule shadowAlphaVert = mg_shader_load("shaders/shadow_alpha.vert",shaderc_vertex_shader);
    VkShaderModule shadowAlphaFrag = mg_shader_load("shaders/shadow_alpha.frag",shaderc_fragment_shader);

    mg_pipeline_desc shadowAlphaDesc = shadowPipeDesc;
        shadowAlphaDesc.cullMode   = VK_CULL_MODE_NONE; // Les feuilles projettent une ombre des deux côtés
        shadowAlphaDesc.shadowlike = true;
        shadowAlphaDesc.vertShader = shadowAlphaVert;
        shadowAlphaDesc.fragShader = shadowAlphaFrag;

    v->pipelines[PIPELINE_SHADOWMAP_ALPHA] = mg_pipeline_create(v->device, &shadowAlphaDesc,VK_NULL_HANDLE);

    vkDestroyShaderModule(v->device, shadowAlphaVert, NULL);
    vkDestroyShaderModule(v->device, shadowAlphaFrag, NULL);

    //PIPELINE DU COMPUTE SHADER 1

    VkDescriptorSetLayoutBinding computeBindings[5] = {
    // 0: voxelAlbedo (ou srcMip)
    { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    // 1: voxelNormal (ou dstMip)
    { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    // 2: voxelDirectLight
    { .binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    // 3: voxelRadianceOut
    { .binding = 3, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT },
    // 4: voxelRadiancePrev (sampler3D)
    { .binding = 4, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT }
    };

    VkDescriptorSetLayoutCreateInfo setLayoutInfo = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 5,
        .pBindings    = computeBindings
    };
    vkCreateDescriptorSetLayout(v->device, &setLayoutInfo, NULL, &v->voxelRadiance.voxelComputeSetLayout);

    VkPipelineLayoutCreateInfo pipeLayoutInfo = {
        .sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts    = &v->voxelRadiance.voxelComputeSetLayout
    };
    vkCreatePipelineLayout(v->device, &pipeLayoutInfo, NULL, &v->voxelRadiance.voxelComputePipeLayout);

    
    VkShaderModule CompMipMapMod = mg_shader_load("shaders/voxel_mipmap.comp",shaderc_compute_shader);
    VkShaderModule CompVertMod = mg_shader_load("shaders/voxel_bounce.comp",shaderc_compute_shader);
    
   
    if (CompMipMapMod == VK_NULL_HANDLE) printf("[PIPELINE_COMPUTE_VOXEL] %s\n", err);

    v->pipelines[PIPELINE_MIPMAP_VOXEL] = mg_compute_pipeline_create(v->device,v->voxelRadiance.voxelComputePipeLayout,
    CompMipMapMod, VK_NULL_HANDLE);
    
    vkDestroyShaderModule(v->device, CompMipMapMod, NULL);
    
    //PIPELINE DU COMPUTE SHADER 2
    
    
   
    if (CompVertMod == VK_NULL_HANDLE) printf("[PIPELINE_COMPUTE_VOXEL] %s\n", err);

    v->pipelines[PIPELINE_COMPUTE_VOXEL] = mg_compute_pipeline_create(v->device,v->voxelRadiance.voxelComputePipeLayout,
    CompVertMod, VK_NULL_HANDLE);
    
    vkDestroyShaderModule(v->device, CompVertMod, NULL);
    
    //PIPELINE DU COMPUTE SHADER 2
    /*

    // (Assure-toi juste que son stageFlags inclut VK_SHADER_STAGE_FRAGMENT_BIT, ce qui est déjà le cas pour ta passe PBR)
    VkDescriptorSetLayoutBinding voxelSet0[1] = {
    // 0: ubo global
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
    };

    // Set 1 : albedoMap (binding 0) + shadowMap (binding 1)
    VkDescriptorSetLayoutBinding voxelSet1[2] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
    };

    // Set 2 : Les 3 textures 3D en écriture (STORAGE_IMAGE pour imageStore)
    VkDescriptorSetLayoutBinding voxelSet2[3] = {
        { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT }, // voxelAlbedo
        { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT }, // voxelNormal
        { .binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT }, // voxelDirectLight
    };

    VkDescriptorSetLayoutCreateInfo DS0 = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, // <-- Corrigé (était 1)
        .pBindings    = voxelSet0
    };
    VkDescriptorSetLayoutCreateInfo DS1 = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2, // <-- Corrigé (était 1)
        .pBindings    = voxelSet1
    };
    VkDescriptorSetLayoutCreateInfo DS2 = {
        .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 3, // <-- Corrigé (était 1)
        .pBindings    = voxelSet2
    };

    vkCreateDescriptorSetLayout(v->device, &DS0, NULL, &v->voxelizeSetLayouts[0]);
    vkCreateDescriptorSetLayout(v->device, &DS1, NULL, &v->voxelizeSetLayouts[1]);
    vkCreateDescriptorSetLayout(v->device, &DS2, NULL, &v->voxelizeSetLayouts[2]);

    // Création du VkPipelineLayout pour PIPELINE_VOXELIZE
    VkDescriptorSetLayout setLayouts[3] = {
        v->voxelizeSetLayouts[0],        // Ton layout existant pour Set 0
        v->voxelizeSetLayouts[1],       // Set 1 (albedo + shadowMap)
        v->voxelizeSetLayouts[2]        // Set 2 (3x image3D)
    };

    VkPushConstantRange pcRange = {
        .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
        .offset     = 0,
        .size       = sizeof(mg_voxelize_push_constants) // model(64) + color(16) + voxelMin/axis(16) + voxelMax/pad(16) = 112 octets
    };
    
    VkPipelineLayoutCreateInfo pipevoxelLayoutInfo = {
        .sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount         = 3,
        .pSetLayouts            = v->voxelizeSetLayouts,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges    = &pcRange
    };
    vkCreatePipelineLayout(v->device, &pipevoxelLayoutInfo, NULL, &v->voxelGraphicPipeLayout);*/

    /*// Set 2 : tes 3 textures 3D en écriture (inchangé)
        VkDescriptorSetLayoutBinding voxelWriteBindings[3] = {
            { .binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
            { .binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT },
            { .binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT }
        };
        VkDescriptorSetLayoutCreateInfo set2Info = {
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 3,
            .pBindings    = voxelWriteBindings
        };
        vkCreateDescriptorSetLayout(v->device, &set2Info, NULL, &v->voxelizeSetLayouts[2]);

        // Set 3 : la Shadow Map seule (1 texture 2D)
        VkDescriptorSetLayoutBinding shadowOnlyBinding = {
            .binding         = 0,
            .descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .descriptorCount = 1,
            .stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT
        };
        VkDescriptorSetLayoutCreateInfo set3Info = {
            .sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 1,
            .pBindings    = &shadowOnlyBinding
        };
        vkCreateDescriptorSetLayout(v->device, &set3Info, NULL, &v->voxelizeSetLayouts[3]);

        // Pipeline Layout de voxelisation : réutilise v->sets[0] et v->sets[1] directement !
        VkDescriptorSetLayout voxelPipeSets[4] = {
            v->sets[0].handle,                // Set 0 : compatible 100% avec v->globalSet
            v->sets[1].handle,                // Set 1 : compatible 100% avec mat->materialSet (3 textures PBR)
            v->voxelizeSetLayouts[2],  // Set 2 : 3x image3D
            v->voxelizeSetLayouts[3]   // Set 3 : shadowMap seule
        };

                VkPushConstantRange pcRange = {
                .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                .offset     = 0,
                .size       = sizeof(mg_voxelize_push_constants) // model(64) + color(16) + voxelMin/axis(16) + voxelMax/pad(16) = 112 octets
            };
    
            VkPipelineLayoutCreateInfo pipevoxelLayoutInfo = {
            .sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount         = 4,
            .pSetLayouts            = voxelPipeSets,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges    = &pcRange
        };
        vkCreatePipelineLayout(v->device, &pipevoxelLayoutInfo, NULL, &v->voxelGraphicPipeLayout);*/

    
        // Compiler voxelize.vert et voxelize.frag avec ton compilateur dynamique
    // Set 3 : Tes 3 textures 3D en écriture (avec ton générateur de bind !)
        mg_set_binding_desc set3Descs[3] = {
            { .binding = 0, .type = MG_SLOT_STORAGE_IMAGE, .stages = VK_SHADER_STAGE_FRAGMENT_BIT }, // voxelAlbedo
            { .binding = 1, .type = MG_SLOT_STORAGE_IMAGE, .stages = VK_SHADER_STAGE_FRAGMENT_BIT }, // voxelNormal
            { .binding = 2, .type = MG_SLOT_STORAGE_IMAGE, .stages = VK_SHADER_STAGE_FRAGMENT_BIT }  // voxelDirectLight
        };

        mg_create_set_layout(v->device, set3Descs, 3, &v->sets[3]);

        // Création de la signature du pipeline de voxelisation (réutilise Sets 0, 1, 2 existants + Set 3 !)
        mg_create_pipelayout(v->device, v->sets, 4, sizeof(mg_voxelize_push_constants),
                            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, &v->voxelRadiance.sigVoxelize);

        mg_load_shader_source("shaders/voxelize.vert", srcVert, sizeof(srcVert));
        mg_load_shader_source("shaders/voxelize.frag", srcFrag, sizeof(srcFrag));
    
        VkShaderModule voxelizeVertMod = mg_compile_glsl_module(v->device, srcVert, shaderc_vertex_shader, err, sizeof(err));
        if (voxelizeVertMod == VK_NULL_HANDLE) printf("[VOXELIZE VERT ERR] %s\n", err);


        VkShaderModule voxelizeFragMod = mg_compile_glsl_module(v->device, srcFrag, shaderc_fragment_shader, err, sizeof(err));
        if (voxelizeFragMod == VK_NULL_HANDLE) printf("[VOXELIZE FRAG ERR] %s\n", err);
    
        // Création du pipeline avec ta signature
        mg_pipeline_desc voxelisePipeDesc = {
            .preset               = MG_PIPE_PRESET_2D_SCREEN,
            .cullMode             = VK_CULL_MODE_NONE,
            .frontFace            = VK_FRONT_FACE_CLOCKWISE,
            .signature            = &v->voxelRadiance.sigVoxelize, // <-- Utilise ta signature mg_* !
            .vertShader           = voxelizeVertMod,
            .fragShader           = voxelizeFragMod,
            .colorFormat          = VK_FORMAT_UNDEFINED,
            .depthFormat          = VK_FORMAT_UNDEFINED,
            .vertexBindings       = &vBind,
            .vertexBindingCount   = 1,
            .vertexAttributes     = vAttrs,
            .vertexAttributeCount = 3,
            .shadowlike           = false
        };
        v->pipelines[PIPELINE_VOXELIZE] = mg_pipeline_create(v->device, &voxelisePipeDesc, VK_NULL_HANDLE);

    

    

    vkDestroyShaderModule(v->device, voxelizeVertMod, NULL);
    vkDestroyShaderModule(v->device, voxelizeFragMod, NULL);




    // =========================================================================
    // 3. HEAPS, GÉOMÉTRIES & TEXTURES
    // =========================================================================
    mg_heap_init(&v->meshHeap, v->carte_graphique, v->device, 64 * 1024 * 1024,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    
    mg_scene_load(&v->meshHeap, "models/glTF-Sample-Assets/Models/Sponza/glTF/Sponza.gltf", &v->sponza);
    mg_mesh_load_gltf(&v->meshHeap, "models/Suzanne.glb", &v->cubeMesh);

    
    // Marge de 16 Mo pour absorber l'alignement mémoire Vulkan des textures KTX
    v->uploadHeap.offset = 0;
    
    VkDeviceSize totalHeapSize = v->sponza.totalTextureBytes + (16 * 1024 * 1024);
    printf("Sponza totalTextureBytes = %llu Mo\n", v->sponza.totalTextureBytes / (1024 * 1024));
    mg_heap_init_for_textures(&v->sponzaTextureHeap, v->carte_graphique, v->device, totalHeapSize);
    printf("1. sponzaTextureHeap OK\n");
    // Textures 1x1 par défaut
    uint8_t whiteRGBA[4]  = { 255, 255, 255, 255 };
    uint8_t normalRGBA[4] = { 128, 128, 255, 255 };
    uint8_t ormRGBA[4]    = { 255, 255, 0,   255 };
    mg_texture_create_1x1(&v->sponzaTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, whiteRGBA,  VK_FORMAT_R8G8B8A8_SRGB,  &v->defaultWhiteTex);
    mg_texture_create_1x1(&v->sponzaTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, normalRGBA, VK_FORMAT_R8G8B8A8_UNORM, &v->defaultNormalTex);
    mg_texture_create_1x1(&v->sponzaTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, ormRGBA,    VK_FORMAT_R8G8B8A8_UNORM, &v->defaultOrmTex);

    printf("2. Textures 1x1 OK\n");
    // Upload des textures KTX de Sponza
    mg_scene_upload_textures(&v->sponzaTextureHeap, &v->uploadHeap, v->graphicsQueue, v->commandPool, &v->sponza, &v->sponza.sponzaTextures,&v->sponza.sponzaTexturesCount);
    printf("3. Upload Sponza OK\n");

    // Texture 3D de radiance (128x128x128, 8 mipmaps, filtrage trilinéaire)

    bool result;// 1. Les 3 textures G-Buffer de voxelisation (128x128x128, 1 seul mip, pas de sampler)
    mg_texture_desc gVoxelDesc = {
        .width         = 128,
        .height        = 128,
        .depth         = 128,
        .mipLevels     = 1,
        .format        = VK_FORMAT_R8G8B8A8_UNORM,
        .usage         = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .createSampler = false
    };
    result = mg_texture_create(&v->vramTextureHeap, &gVoxelDesc, &v->voxelRadiance.voxelAlbedo);
    result = mg_texture_create(&v->vramTextureHeap, &gVoxelDesc, &v->voxelRadiance.voxelNormal);

    gVoxelDesc.format = VK_FORMAT_R16G16B16A16_SFLOAT; // Haute précision pour la lumière directe
    result = mg_texture_create(&v->vramTextureHeap, &gVoxelDesc, &v->voxelRadiance.voxelDirectLight);

    // 2. Tes 2 textures ping-pong de radiance (128x128x128, 8 mipmaps, filtrage trilinéaire)
    mg_texture_desc radDesc = {
        .width         = 128,
        .height        = 128,
        .depth         = 128,
        .mipLevels     = 8,
        .format        = VK_FORMAT_R16G16B16A16_SFLOAT,
        .usage         = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .createSampler = true,
        .filter        = VK_FILTER_LINEAR,
        .addressMode   = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    };
    result = mg_texture_create(&v->vramTextureHeap, &radDesc, &v->voxelRadiance.voxelRadiance[0]);
    result = mg_texture_create(&v->vramTextureHeap, &radDesc, &v->voxelRadiance.voxelRadiance[1]);

    mg_immediate_submit(v, helper_init_voxel_layouts, v);


    // Dans ta structure mg_vulkan : remplace VkDescriptorSet shadowSet; par VkDescriptorSet shadowSets[2];

    for (int i = 0; i < 2; i++) {
    mg_binding_write shadowAndGiWrites[2] = {
        {
            .binding   = 0,
            .type      = MG_SLOT_TEXTURE_2D,
            .imageView = sc->shadowImageView,
            .sampler   = sc->shadowSampler
        },
        {
            .binding   = 1,
            .type      = MG_SLOT_TEXTURE_2D, // C'est le même VkDescriptorType (COMBINED_IMAGE_SAMPLER)
            .imageView = v->voxelRadiance.voxelRadiance[i].view,
            .sampler   = v->voxelRadiance.voxelRadiance[i].sampler
        }
    };

    v->shadowSets[i] = mg_descriptor_create(
        v->device,
        v->descriptorPool,
        &v->frameRing,
        &v->sets[2],
        shadowAndGiWrites,
        2 // <-- On écrit maintenant les 2 bindings !
    );
    }

    
    // =========================================================================
    // 4. MATÉRIAUX (Maintenant que v->pipelines[PIPELINE_FINAL] et v->sig3D sont prêts)
    // =========================================================================
    
    // Matériau du cube/Suzanne (utilise les textures 1x1 par défaut pour Normal et ORM)
    mg_binding_write cubeWrites[3] = {
        { .binding = 0, .type = MG_SLOT_TEXTURE_2D, .imageView = v->tvImageView,           .sampler = v->tvSampler },
        { .binding = 1, .type = MG_SLOT_TEXTURE_2D, .imageView = v->defaultNormalTex.view, .sampler = v->defaultNormalTex.sampler },
        { .binding = 2, .type = MG_SLOT_TEXTURE_2D, .imageView = v->defaultOrmTex.view,    .sampler = v->defaultOrmTex.sampler }
    };
    mg_material_create(v->device, v->descriptorPool, "CubeMire", v->pipelines[PIPELINE_FINAL], &v->sig3D, cubeWrites, 3, &v->cubeMaterial);

    // Matériaux de Sponza
    v->sponza.sponzaMaterialCount = v->sponza.cpu_materialCount;
    v->sponza.sponzaMaterials = calloc(v->sponza.sponzaMaterialCount, sizeof(mg_material));

    for (uint32_t m = 0; m < v->sponza.sponzaMaterialCount; m++) {
        const mg_cpu_material* cpuMat = &v->sponza.cpu_materials[m];

        const mg_texture* baseTex = (cpuMat->baseColorTexIndex >= 0 && v->sponza.sponzaTextures[cpuMat->baseColorTexIndex].view)
            ? &v->sponza.sponzaTextures[cpuMat->baseColorTexIndex] : &v->defaultWhiteTex;
        const mg_texture* normTex = (cpuMat->normalTexIndex >= 0 && v->sponza.sponzaTextures[cpuMat->normalTexIndex].view)
            ? &v->sponza.sponzaTextures[cpuMat->normalTexIndex] : &v->defaultNormalTex;
        const mg_texture* ormTex  = (cpuMat->ormTexIndex >= 0 && v->sponza.sponzaTextures[cpuMat->ormTexIndex].view)
            ? &v->sponza.sponzaTextures[cpuMat->ormTexIndex] : &v->defaultOrmTex;

        mg_binding_write matWrites[3] = {
            { .binding = 0, .type = MG_SLOT_TEXTURE_2D, .imageView = baseTex->view, .sampler = baseTex->sampler },
            { .binding = 1, .type = MG_SLOT_TEXTURE_2D, .imageView = normTex->view, .sampler = normTex->sampler },
            { .binding = 2, .type = MG_SLOT_TEXTURE_2D, .imageView = ormTex->view,  .sampler = ormTex->sampler }
        };

        mg_material_create(v->device, v->descriptorPool, cpuMat->name, v->pipelines[PIPELINE_FINAL], &v->sig3D, matWrites, 3, &v->sponza.sponzaMaterials[m]);
    }

    // 5. Nettoyage RAM CPU
    mg_scene_free_cpu_data(&v->sponza);
    mg_init_voxel_descriptors(v);

    

    printf("PIPELINE_TV                 : %p\n", (void*)v->pipelines[PIPELINE_TV]);
    printf("PIPELINE_GRID               : %p\n", (void*)v->pipelines[PIPELINE_GRID]);
    printf("PIPELINE_ALPHA              : %p\n", (void*)v->pipelines[PIPELINE_ALPHA]);
    printf("PIPELINE_SHADOWMAP          : %p\n", (void*)v->pipelines[PIPELINE_SHADOWMAP]);
    printf("PIPELINE_SHADOWMAP_ALPHA    : %p\n", (void*)v->pipelines[PIPELINE_SHADOWMAP_ALPHA]);
    printf("PIPELINE_MIPMAP_VOXEL       : %p\n", (void*)v->pipelines[PIPELINE_MIPMAP_VOXEL]);
    printf("PIPELINE_COMPUTE_VOXEL      : %p\n", (void*)v->pipelines[PIPELINE_COMPUTE_VOXEL]);
    printf("PIPELINE_VOXELIZE           : %p\n", (void*)v->pipelines[PIPELINE_VOXELIZE]);
    printf("pipelines[PIPELINE_FINAL]                      : %p\n", (void*)v->pipelines[PIPELINE_FINAL]);

    return true;
}

void hex_dump(const void *data, size_t size) {
    const uint8_t *bytes = (const uint8_t *)data;

    for (size_t i = 0; i < size; i += 16) {
        // 1. Offset (adresse relative sur 8 chiffres)
        printf("%08zx  ", i);

        // 2. Affichage des 16 octets en hexadécimal (%02X)
        for (size_t j = 0; j < 16; j++) {
            if (i + j < size) {
                printf("%02X ", bytes[i + j]);
            } else {
                printf("   "); // Comble le vide sur la dernière ligne
            }
            if (j == 7) printf(" "); // Séparation visuelle au milieu (8 + 8)
        }

        // 3. Affichage ASCII à droite
        printf(" |");
        for (size_t j = 0; j < 16 && (i + j) < size; j++) {
            uint8_t c = bytes[i + j];
            printf("%c", isprint(c) ? c : '.');
        }
        printf("|\n");
    }
}

void mg_scene_free(mg_vulkan* v,mg_loaded_scene* scene) {
// 1. Nettoyer la scène Sponza (meshes + données CPU)
    if (scene->parts_opaque) {
        for (uint32_t i = 0; i < scene->partCount0; i++) {
            mg_mesh_destroy(v->device, &scene->parts_opaque[i].mesh);
        }
        free(scene->parts_opaque);
        v->sponza.parts_opaque = NULL;
        v->sponza.partCount0 = 0;
    }
    if (scene->parts_transparent) {
        for (uint32_t i = 0; i < scene->partCount1; i++) {
            mg_mesh_destroy(v->device, &scene->parts_transparent[i].mesh);
        }
        free(scene->parts_transparent);
        v->sponza.parts_transparent = NULL;
        v->sponza.partCount1 = 0;
    }
}

void mg_destroy_3d_demo(mg_vulkan* v) {
    
    printf("swapchainDepthHeap : %p\n", (void*)v->swapchainDepthHeap.memory);
    printf("vramHeap           : %p\n", (void*)v->vramHeap.memory);
    printf("stagingLoadHeap    : %p\n", (void*)v->stagingLoadHeap.memory);
    printf("vramBufferHeap     : %p\n", (void*)v->vramBufferHeap.memory);
    printf("vramTextureHeap    : %p\n", (void*)v->vramTextureHeap.memory);
    printf("uploadHeap         : %p\n", (void*)v->uploadHeap.memory);
    printf("meshHeap           : %p\n", (void*)v->meshHeap.memory);

    if (!v || v->device == VK_NULL_HANDLE) return;

    // 1. S'assurer que le GPU a terminé tout travail en cours
    vkDeviceWaitIdle(v->device);

    // Détruire les textures par défaut 1x1
    mg_texture_destroy(v->device, &v->defaultWhiteTex);
    mg_texture_destroy(v->device, &v->defaultNormalTex);
    mg_texture_destroy(v->device, &v->defaultOrmTex);

    mg_texture_destroy(v->device, &v->voxelRadiance.voxelDirectLight);
    mg_texture_destroy(v->device, &v->voxelRadiance.voxelAlbedo);
    mg_texture_destroy(v->device, &v->voxelRadiance.voxelNormal);
    mg_texture_destroy(v->device, &v->voxelRadiance.voxelRadiance[0]);
    mg_texture_destroy(v->device, &v->voxelRadiance.voxelRadiance[1]);

    // Détruire les textures GPU de Sponza
    if (v->sponza.sponzaTextures) {
        for (uint32_t i = 0; i < v->sponza.sponzaTexturesCount; i++) {
            mg_texture_destroy(v->device, &v->sponza.sponzaTextures[i]);
        }
        free(v->sponza.sponzaTextures);
        v->sponza.sponzaTextures = NULL;
    }

    // Détruire les matériaux de Sponza (s'ils contiennent des buffers/sets ou juste de la RAM)
    if (v->sponza.sponzaMaterials) {
        free(v->sponza.sponzaMaterials);
        v->sponza.sponzaMaterials = NULL;
        v->sponza.sponzaMaterialCount = 0;
    }
    
    
    mg_scene_free(v,&v->sponza);
    mg_scene_free_cpu_data(&v->sponza); // Si pas déjà appelé après l'upload GPU
    mg_scene_free_materials_data(&v->sponza);
    
    /*if (v->sponzaParts) {
    for (uint32_t i = 0; i < v->sponzaCount; i++) {
        mg_buffer_destroy(v->device, &v->sponzaParts[i].mesh.vertexBuffer);
        mg_buffer_destroy(v->device, &v->sponzaParts[i].mesh.indexBuffer);
    }
    free(v->sponzaParts);
    v->sponzaParts = NULL;
    v->sponzaCount = 0;
    }*/
    
    // 2. Détruire le sampler, l'imageView et l'image du shadow map
    if (Vswapchain_Static.shadowSampler != VK_NULL_HANDLE)   vkDestroySampler(v->device, Vswapchain_Static.shadowSampler, NULL);
    if (Vswapchain_Static.shadowImageView != VK_NULL_HANDLE) vkDestroyImageView(v->device, Vswapchain_Static.shadowImageView, NULL);
    if (Vswapchain_Static.shadowImage != VK_NULL_HANDLE)     vkDestroyImage(v->device, Vswapchain_Static.shadowImage, NULL);
    
    // 2. Détruire le Pipeline 3D
    if (v->pipelines[PIPELINE_FINAL] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_FINAL], NULL);
        v->pipelines[PIPELINE_FINAL] = VK_NULL_HANDLE;
    }
    
    if (v->pipelines[PIPELINE_GRID] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_GRID], NULL);
        v->pipelines[PIPELINE_GRID] = VK_NULL_HANDLE;
    }
    
    if (v->pipelines[PIPELINE_ALPHA] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_ALPHA], NULL);
        v->pipelines[PIPELINE_ALPHA] = VK_NULL_HANDLE;
    }

    if (v->pipelines[PIPELINE_SHADOWMAP] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_SHADOWMAP], NULL);
        v->pipelines[PIPELINE_SHADOWMAP] = VK_NULL_HANDLE;
    }
    
    if (v->pipelines[PIPELINE_SHADOWMAP_ALPHA] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_SHADOWMAP_ALPHA], NULL);
        v->pipelines[PIPELINE_SHADOWMAP_ALPHA] = VK_NULL_HANDLE;
    }

    if (v->pipelines[PIPELINE_MIPMAP_VOXEL] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_MIPMAP_VOXEL], NULL);
        v->pipelines[PIPELINE_MIPMAP_VOXEL] = VK_NULL_HANDLE;
    }
    if (v->pipelines[PIPELINE_COMPUTE_VOXEL] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_COMPUTE_VOXEL], NULL);
        v->pipelines[PIPELINE_COMPUTE_VOXEL] = VK_NULL_HANDLE;
    }
    if (v->pipelines[PIPELINE_VOXELIZE] != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipelines[PIPELINE_VOXELIZE], NULL);
        v->pipelines[PIPELINE_VOXELIZE] = VK_NULL_HANDLE;
    }

    // 3. Nettoyer la référence du Matériau et détruire la Signature (PipelineLayout)
    memset(&v->cubeMaterial, 0, sizeof(v->cubeMaterial));
    mg_signature_destroy(v->device, &v->sig3D);
    mg_signature_destroy(v->device, &v->voxelRadiance.sigVoxelize);
    v->globalSet = VK_NULL_HANDLE;

    mg_set_layout_destroy(v->device, &v->sets[0]);
    mg_set_layout_destroy(v->device, &v->sets[1]);
    mg_set_layout_destroy(v->device, &v->sets[2]);
    mg_set_layout_destroy(v->device, &v->sets[3]);
    
    vkDestroyPipelineLayout(v->device, v->voxelRadiance.voxelComputePipeLayout, NULL);
    //vkDestroyPipelineLayout(v->device, v->voxelRadiance.voxelGraphicPipeLayout, NULL);
    
    vkDestroyDescriptorSetLayout(v->device, v->voxelRadiance.voxelizeSetLayouts[0], NULL);
    vkDestroyDescriptorSetLayout(v->device, v->voxelRadiance.voxelizeSetLayouts[1], NULL);
    vkDestroyDescriptorSetLayout(v->device, v->voxelRadiance.voxelizeSetLayouts[2], NULL);
    vkDestroyDescriptorSetLayout(v->device, v->voxelRadiance.voxelComputeSetLayout, NULL);

    // 4. Détruire les ressources géométriques et textures (Buffers, Images, ImageViews)
    mg_mesh_destroy(v->device, &v->cubeMesh);
    mg_texture_destroy(v->device, &v->depthTex);

    // 5. Libérer les Heaps VRAM (vkFreeMemory)
    
    mg_heap_destroy(&v->meshHeap);
    // 5. Libérer les Heaps VRAM (vkFreeMemory)
   
    mg_heap_destroy(&v->vramTextureHeap); // <-- Le bloc de 259 Mo
    mg_heap_destroy(&v->vramBufferHeap);  // (par sécurité si initialisé)
    mg_heap_destroy(&v->uploadHeap);      // (par sécurité si initialisé)
    mg_heap_destroy(&v->sponzaTextureHeap);
}






/*
bool Test_gltf(void) {
        // 1. Parser le fichier (.glb ou .gltf) et charger les buffers binaires
        cgltf_options options = {0};
        cgltf_data* data = NULL;
        if (cgltf_parse_file(&options, "models/Suzanne.glb", &data) != cgltf_result_success) {
            printf("Erreur parsing glTF\n");
            return false;
        }
        if (cgltf_load_buffers(&options, data, "models/Suzanne.glb") != cgltf_result_success) {
            cgltf_free(data);
            return false;
        }

// 2. Récupérer la première primitive du premier mesh
        cgltf_primitive* prim = &data->meshes[0].primitives[0];

        // 3. Trouver les accesseurs (POSITION, NORMAL, TEXCOORD_0)
        cgltf_accessor *posAcc = NULL, *normAcc = NULL, *uvAcc = NULL;
        for (cgltf_size i = 0; i < prim->attributes_count; i++) {
            cgltf_attribute* attr = &prim->attributes[i];
            if (attr->type == cgltf_attribute_type_position) posAcc = attr->data;
            if (attr->type == cgltf_attribute_type_normal)   normAcc = attr->data;
            if (attr->type == cgltf_attribute_type_texcoord && attr->index == 0) uvAcc = attr->data;
        }

        // 4. Lire les sommets dans ton format entrelacé (pos + normal + uv)
        size_t vertexCount = posAcc->count;
        mg_vertex_3d* vertices = malloc(vertexCount * sizeof(mg_vertex_3d)); // Adapte avec ton struct vertex

        for (size_t i = 0; i < vertexCount; i++) {
            // cgltf_accessor_read_float gère automatiquement le stride, l'offset et les conversions !
            cgltf_accessor_read_float(posAcc, i, vertices[i].pos, 3);
            
            if (normAcc) cgltf_accessor_read_float(normAcc, i, vertices[i].normal, 3);
            else         { vertices[i].normal[0] = 0; vertices[i].normal[1] = 1; vertices[i].normal[2] = 0; }
            
            if (uvAcc)   cgltf_accessor_read_float(uvAcc, i, vertices[i].uv, 2);
            else         { vertices[i].uv[0] = 0; vertices[i].uv[1] = 0; }
        }

        // 5. Lire les indices en uint32_t (même si le glTF les stocke en uint8 ou uint16)
        size_t indexCount = prim->indices->count;
        uint32_t* indices = malloc(indexCount * sizeof(uint32_t));
        for (size_t i = 0; i < indexCount; i++) {
            indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
        }

        // 6. Ici, tu envoies `vertices` et `indices` dans ton `mg_mesh` Vulkan !
        // ...

        // 7. Nettoyage
        free(vertices);
        free(indices);
        cgltf_free(data);
}*/
// ============================================================================
// NEXT FRAME
// ============================================================================
void mg_gui_draw_shader_editor(mg_vulkan* v);

extern float s_sunAzimuth;  // Rotation horizontale (radians)
extern float s_sunElevation; // Hauteur du soleil (radians)
extern float s_biasConstant;
extern float s_biasSlope;
extern float s_shaderBias;

static inline void mg_drawshadowmap(VkCommandBuffer cmd,mg_vulkan* v,mg_object_push_constants objPC,uint32_t globalOffset)
{
            // A. Barrière : passer shadowImage de UNDEFINED -> DEPTH_STENCIL_ATTACHMENT_OPTIMAL
        VkImageMemoryBarrier toDepthBarrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .image = Vswapchain_Static.shadowImage,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }
        };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
                            0, 0, NULL, 0, NULL, 1, &toDepthBarrier);

        // B. Ouvrir le Dynamic Rendering Depth-Only (2048x2048)
        VkRenderingAttachmentInfo shadowDepthAtt = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = Vswapchain_Static.shadowImageView,
            .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .clearValue.depthStencil = { 1.0f, 0 }
        };
        VkRenderingInfo shadowRenderInfo = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = { {0, 0}, { SHADOW_MAP_SIZE, SHADOW_MAP_SIZE } },
            .layerCount = 1,
            .pDepthAttachment = &shadowDepthAtt
        };
        vkCmdBeginRendering(cmd, &shadowRenderInfo);

        VkViewport shadowVp = { 0.0f, 0.0f, (float)SHADOW_MAP_SIZE, (float)SHADOW_MAP_SIZE, 0.0f, 1.0f };
        VkRect2D shadowScissor = { {0, 0}, { SHADOW_MAP_SIZE, SHADOW_MAP_SIZE } };
        vkCmdSetViewport(cmd, 0, 1, &shadowVp);
        vkCmdSetScissor(cmd, 0, 1, &shadowScissor);

        // C. Dessiner uniquement les primitives opaques dans la Shadow Map
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_SHADOWMAP]);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->sig3D.pipelineLayout,
                                0, 1, &v->globalSet, 1, &globalOffset);

        
        vkCmdSetDepthBiasEnable(cmd, VK_TRUE);
        vkCmdSetDepthBias(cmd, s_biasConstant, 0.0f, s_biasSlope);
        bool needAlphaSwitch = true;
        int32_t last_matIdx = -2;

        for (uint32_t i = 0; i < v->sponza.partCount0; i++) {
            const mg_scene_part* part = &v->sponza.parts_opaque[i];

            if (part->isAlphaMasked) {
                // 1. Bascule UNIQUE vers le pipeline avec fragment shader (discard)
                if (needAlphaSwitch) {
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_SHADOWMAP_ALPHA]);
                    needAlphaSwitch = false;
                }

                // 2. Bind du Set 1 (texture uAlbedo) + seuil alphaCutoff dans objPC.params[3]
                int32_t matIdx = part->materialIndex;
                if (matIdx != last_matIdx) {
                    VkDescriptorSet matSet = (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount)
                        ? v->sponza.sponzaMaterials[matIdx].materialSet   // <-- Remplace '.set' par le nom exact de ton champ VkDescriptorSet
                        : v->cubeMaterial.materialSet;

                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->sig3D.pipelineLayout,
                                            1, 1, &matSet, 0, NULL);
                    objPC.params[3] = 0.5f;
                    last_matIdx = matIdx;
                }
            }

            // 3. Push constants + Draw
            memcpy(objPC.model, part->model, sizeof(float) * 16);
            vkCmdPushConstants(cmd, v->sig3D.pipelineLayout,
                            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                            0, sizeof(ObjectPushConstants), &objPC);

            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &part->mesh.vertexBuffer.handle, &offset);
            vkCmdBindIndexBuffer(cmd, part->mesh.indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, part->mesh.indexCount, 1, 0, 0, 0);
        }

        vkCmdEndRendering(cmd);
        vkCmdSetDepthBiasEnable(cmd, VK_FALSE);

        // D. Barrière : passer shadowImage en SHADER_READ_ONLY_OPTIMAL pour la passe principale
        VkImageMemoryBarrier toShaderReadBarrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .image = Vswapchain_Static.shadowImage,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }
        };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                            0, 0, NULL, 0, NULL, 1, &toShaderReadBarrier);
}

static VkWriteDescriptorSet make_img_write(VkDescriptorSet set, uint32_t binding, VkDescriptorType type, const VkDescriptorImageInfo* info) {
    return (VkWriteDescriptorSet){
        .sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet          = set,
        .dstBinding      = binding,
        .descriptorCount = 1,
        .descriptorType  = type,
        .pImageInfo      = info
    };
}

void mg_init_voxel_descriptors(mg_vulkan* v)
{
    // 1. Allocation des sets
    VkDescriptorSetLayout layouts[17];
    layouts[0] = v->sets[3].handle; // Set 2 pour PIPELINE_VOXELIZE
    for (int i = 1; i < 17; i++) {
        layouts[i] = v->voxelRadiance.voxelComputeSetLayout; // 2 sets bounce + 14 sets mipmap
    }

    VkDescriptorSet allocatedSets[17];
    VkDescriptorSetAllocateInfo allocInfo = {
        .sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool     = v->descriptorPool, // Ton pool existant (vérifie qu'il a assez de STORAGE_IMAGE et COMBINED_IMAGE_SAMPLER)
        .descriptorSetCount = 17,
        .pSetLayouts        = layouts
    };
    vkAllocateDescriptorSets(v->device, &allocInfo, allocatedSets);

    v->voxelRadiance.voxelizeWriteSet    = allocatedSets[0];
    v->voxelRadiance.voxelBounceSet[0]   = allocatedSets[1];
    v->voxelRadiance.voxelBounceSet[1]   = allocatedSets[2];
    for (int m = 0; m < 7; m++) {
        v->voxelRadiance.voxelMipSets[0][m] = allocatedSets[3 + m];
        v->voxelRadiance.voxelMipSets[1][m] = allocatedSets[10 + m];
    }

    // 2. Mise à jour du Set de Voxelisation (Set 2 : bindings 0, 1, 2)
    VkDescriptorImageInfo voxWriteInfos[3] = {
        { VK_NULL_HANDLE, v->voxelRadiance.voxelAlbedo.view,      VK_IMAGE_LAYOUT_GENERAL },
        { VK_NULL_HANDLE, v->voxelRadiance.voxelNormal.view,      VK_IMAGE_LAYOUT_GENERAL },
        { VK_NULL_HANDLE, v->voxelRadiance.voxelDirectLight.view, VK_IMAGE_LAYOUT_GENERAL }
    };
    VkWriteDescriptorSet voxWrites[3] = {
        make_img_write(v->voxelRadiance.voxelizeWriteSet, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &voxWriteInfos[0]),
        make_img_write(v->voxelRadiance.voxelizeWriteSet, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &voxWriteInfos[1]),
        make_img_write(v->voxelRadiance.voxelizeWriteSet, 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &voxWriteInfos[2])
    };
    vkUpdateDescriptorSets(v->device, 3, voxWrites, 0, NULL);

    // 3. Mise à jour des Sets Compute (Bounce + Mipmaps pour Ping-Pong 0 et 1)
    for (int p = 0; p < 2; p++) {
        int prev = 1 - p;

        // A. Set Bounce (voxel_bounce.comp)
        // Remarque : on utilise directement v->voxelRadiance[p].mipViews[0] et v->voxelRadiance[prev].sampler !
        VkDescriptorImageInfo bounceInfos[5] = {
            { VK_NULL_HANDLE, v->voxelRadiance.voxelAlbedo.view,             VK_IMAGE_LAYOUT_GENERAL },
            { VK_NULL_HANDLE, v->voxelRadiance.voxelNormal.view,             VK_IMAGE_LAYOUT_GENERAL },
            { VK_NULL_HANDLE, v->voxelRadiance.voxelDirectLight.view,        VK_IMAGE_LAYOUT_GENERAL },
            { VK_NULL_HANDLE, v->voxelRadiance.voxelRadiance[p].mipViews[0], VK_IMAGE_LAYOUT_GENERAL },
            { v->voxelRadiance.voxelRadiance[prev].sampler, v->voxelRadiance.voxelRadiance[prev].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }
        };
        VkWriteDescriptorSet bounceWrites[5] = {
            make_img_write(v->voxelRadiance.voxelBounceSet[p], 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &bounceInfos[0]),
            make_img_write(v->voxelRadiance.voxelBounceSet[p], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &bounceInfos[1]),
            make_img_write(v->voxelRadiance.voxelBounceSet[p], 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &bounceInfos[2]),
            make_img_write(v->voxelRadiance.voxelBounceSet[p], 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &bounceInfos[3]),
            make_img_write(v->voxelRadiance.voxelBounceSet[p], 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &bounceInfos[4])
        };
        vkUpdateDescriptorSets(v->device, 5, bounceWrites, 0, NULL);

        // B. Sets Mipmap (voxel_mipmap.comp) : m = 1..7
        for (uint32_t m = 1; m < 8; m++) {
            VkDescriptorSet mipSet = v->voxelRadiance.voxelMipSets[p][m - 1];
            VkDescriptorImageInfo mipInfos[5] = {
                { VK_NULL_HANDLE, v->voxelRadiance.voxelRadiance[p].mipViews[m - 1], VK_IMAGE_LAYOUT_GENERAL }, // binding 0: srcMip
                { VK_NULL_HANDLE, v->voxelRadiance.voxelRadiance[p].mipViews[m],     VK_IMAGE_LAYOUT_GENERAL }, // binding 1: dstMip
                { VK_NULL_HANDLE, v->voxelRadiance.voxelDirectLight.view,            VK_IMAGE_LAYOUT_GENERAL }, // dummy valide
                { VK_NULL_HANDLE, v->voxelRadiance.voxelRadiance[p].mipViews[0],     VK_IMAGE_LAYOUT_GENERAL }, // dummy valide
                { v->voxelRadiance.voxelRadiance[prev].sampler, v->voxelRadiance.voxelRadiance[prev].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } // dummy valide
            };
            VkWriteDescriptorSet mipWrites[5] = {
                make_img_write(mipSet, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &mipInfos[0]),
                make_img_write(mipSet, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &mipInfos[1]),
                make_img_write(mipSet, 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &mipInfos[2]),
                make_img_write(mipSet, 3, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,         &mipInfos[3]),
                make_img_write(mipSet, 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &mipInfos[4])
            };
            vkUpdateDescriptorSets(v->device, 5, mipWrites, 0, NULL);
        }
    }
}

static void cmd_voxel_barrier(
    VkCommandBuffer cmd,
    VkImage image,
    uint32_t baseMip, uint32_t mipCount,
    VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess,
    VkImageLayout oldLayout, VkImageLayout newLayout)
{
    VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = srcStage,
        .srcAccessMask = srcAccess,
        .dstStageMask = dstStage,
        .dstAccessMask = dstAccess,
        .oldLayout = oldLayout,
        .newLayout = newLayout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = baseMip,
            .levelCount = mipCount,
            .baseArrayLayer = 0,
            .layerCount = 1
        }
    };

    VkDependencyInfo depInfo = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier
    };

    vkCmdPipelineBarrier2(cmd, &depInfo);
}

void mg_record_voxel_gi(VkCommandBuffer cmd, mg_vulkan *v, 
                        uint32_t frameCounter,
                        const uint32_t DynamicOffsets,
                        mg_render_pass_ctx *pctx,
                        mg_object_push_constants *pobjData)
{
    const uint32_t curr = frameCounter % 2;
    const uint32_t prev = 1 - curr;

    // 1. Clear des 3 grilles G-Buffer + grille Radiance courante
    VkImage clearTargets[4] = {
        v->voxelRadiance.voxelAlbedo.image,
        v->voxelRadiance.voxelNormal.image,
        v->voxelRadiance.voxelDirectLight.image,
        v->voxelRadiance.voxelRadiance[curr].image
    };

    VkClearColorValue zero = { .float32 = {0.0f, 0.0f, 0.0f, 0.0f} };
    for (int i = 0; i < 4; i++) {
        uint32_t mips = (i == 3) ? VOXEL_MIP_LEVELS : 1;
        cmd_voxel_barrier(cmd, clearTargets[i], 0, mips,
            VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, 0,
            VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);

        VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1 };
        vkCmdClearColorImage(cmd, clearTargets[i], VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);

        cmd_voxel_barrier(cmd, clearTargets[i], 0, mips,
            VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    }

    // 2. Passe de Voxelisation (128x128, 3 axes)
    VkRenderingInfo renderInfo = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, {VOXEL_RES, VOXEL_RES} },
        .layerCount = 1
    };
    vkCmdBeginRendering(cmd, &renderInfo);

    VkViewport vp = { 0.0f, 0.0f, (float)VOXEL_RES, (float)VOXEL_RES, 0.0f, 1.0f };
    VkRect2D sc = { {0, 0}, {VOXEL_RES, VOXEL_RES} };
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_VOXELIZE]);
    
    // CORRECTION 1 : On utilise v->sigVoxelize.pipelineLayout partout ici
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->voxelRadiance.sigVoxelize.pipelineLayout, 0, 1, &v->globalSet, 1, &DynamicOffsets);
    // Set 2 : Shadow Map (avec v->sigVoxelize.pipelineLayout et &v->shadowSets[curr])
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->voxelRadiance.sigVoxelize.pipelineLayout, 2, 1, &v->shadowSets[curr], 0, NULL);
    // CORRECTION 2 : voxelizeWriteSet est sur le Set 3 (et non le Set 2)
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->voxelRadiance.sigVoxelize.pipelineLayout, 3, 1, &v->voxelRadiance.voxelizeWriteSet, 0, NULL);

    mg_voxelize_push_constants pushed_constant = {
        .color = { 1.0f, 1.0f, 1.0f, 1.0f },
        .voxelMin = { -20.0f, -5.0f, -20.0f },
        .voxelMax = { 20.0f, 25.0f, 20.0f }
    };
        
    for (uint32_t axis = 0; axis < 3; axis++) {
        int32_t last_matIdx = -2;
        pushed_constant.axis = axis;
        for (uint32_t i = 0; i < v->sponza.partCount0; i++) {
            int32_t matIdx = v->sponza.parts_opaque[i].materialIndex;

            if (matIdx != last_matIdx) {
                mg_material* mat = (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount)
                                ? &v->sponza.sponzaMaterials[matIdx]
                                : &v->cubeMaterial;

                // CORRECTION 1 bis : v->sigVoxelize.pipelineLayout ici aussi
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->voxelRadiance.sigVoxelize.pipelineLayout,
                                        1, 1, &mat->materialSet, 0, NULL);
                last_matIdx = matIdx;
            }
            
            memcpy(pushed_constant.model, v->sponza.parts_opaque[i].model, sizeof(float) * 16);
            
            // CORRECTION 1 ter : v->sigVoxelize.pipelineLayout ici aussi
            vkCmdPushConstants(
                cmd,
                v->voxelRadiance.sigVoxelize.pipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(mg_voxelize_push_constants),
                &pushed_constant
            );

            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &v->sponza.parts_opaque[i].mesh.vertexBuffer.handle, &offset);
            vkCmdBindIndexBuffer(cmd, v->sponza.parts_opaque[i].mesh.indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, v->sponza.parts_opaque[i].mesh.indexCount, 1, 0, 0, 0);
        }
    }

    vkCmdEndRendering(cmd);

    // 3. Rebond de radiosité (voxel_bounce.comp)
    for (int i = 0; i < 3; i++) {
        cmd_voxel_barrier(cmd, clearTargets[i], 0, 1,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    }

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->pipelines[PIPELINE_COMPUTE_VOXEL]);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->voxelRadiance.voxelComputePipeLayout, 0, 1, &v->voxelRadiance.voxelBounceSet[curr], 0, NULL);
    vkCmdDispatch(cmd, 32, 32, 32);

    // 4. Génération des 7 mips restants (mip 1 -> mip 7)
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->pipelines[PIPELINE_MIPMAP_VOXEL]);

    for (uint32_t m = 1; m < VOXEL_MIP_LEVELS; m++) {
        cmd_voxel_barrier(cmd, v->voxelRadiance.voxelRadiance[curr].image, m - 1, 1,
            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
            VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, v->voxelRadiance.voxelComputePipeLayout, 0, 1, &v->voxelRadiance.voxelMipSets[curr][m - 1], 0, NULL);

        uint32_t mipRes = VOXEL_RES >> m;
        uint32_t groups = (mipRes + 3) / 4;
        vkCmdDispatch(cmd, groups, groups, groups);
    }

    // 5. Transition finale pour le Cone Tracing
    cmd_voxel_barrier(cmd, v->voxelRadiance.voxelRadiance[curr].image, 0, VOXEL_MIP_LEVELS,
        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        VK_ACCESS_2_SHADER_READ_BIT,
        VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}



void mg_vulkan_next_frame(uint32_t win_width, uint32_t win_height) {
    mg_vulkan* v = &Vvulkan_Static;
    mg_swapchain* sc = &Vswapchain_Static;

    if (win_width == 0 || win_height == 0) {
        Sleep(10);
        return;
    }

    if (win_width != sc->swapchainExtent.width || win_height != sc->swapchainExtent.height) {
        mg_swapchain_recreate(v, sc, win_width, win_height);
        return;
    }

    // Sélection de la frame active (0 ou 1)
    mg_frame_data* frame = &v->frames[v->currentFrame];

    // 1. Attendre uniquement que CETTE tranche de frame soit libre côté GPU
    vkWaitForFences(v->device, 1, &frame->inFlightFence, VK_TRUE, UINT64_MAX);

    // 2. Acquérir l'image Swapchain en utilisant le sémaphore de CETTE frame
    uint32_t imageIndex = 0;
    VkResult res = vkAcquireNextImageKHR(
        v->device,
        sc->swapchain,
        UINT64_MAX,
        frame->imageAvailableSem,
        VK_NULL_HANDLE,
        &imageIndex
    );

    if (res == VK_ERROR_OUT_OF_DATE_KHR) {
        mg_swapchain_recreate(v, sc, win_width, win_height);
        return;
    }

    // 3. IMPORTANT : Ne réinitialiser la Fence qu'APRÈS le pushed_constant OUT_OF_DATE_KHR !
    // (Sinon, si on fait un return anticipé au-dessus, la fence resterait non-signalée et bloquerait au tour suivant)
    vkResetFences(v->device, 1, &frame->inFlightFence);

    // 4. Réinitialiser le curseur de la tranche Ring Buffer correspondant à cette frame
    mg_ring_begin_frame(&v->frameRing, v->currentFrame);
    uint32_t globalOffset = 0;
    mg_global_frame_ubo* ubo = MG_RING_PUSH_UBO(&v->frameRing, mg_global_frame_ubo, &globalOffset);
    mg_object_push_constants objPC = { .color = { 1.0f, 1.0f, 1.0f, 1.0f } };
    sn_Interface* itf = mg_get();
                                          
    // 5. Préparation UI & Enregistrement des commandes dans frame->commandBuffer
    mg_tick();
    mg_gui_new_frame();
    mg_gui_draw_ui();
    mg_gui_draw_ui2();
    mg_gui_draw_shader_editor(v);

    VkCommandBuffer cmd = frame->commandBuffer;
    vkResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vkBeginCommandBuffer(cmd, &beginInfo);

    if (g_tv_vram.dirty) {
            g_tv_vram.dirty = false;
            size_t bytes = TV_WIDTH * TV_HEIGHT * sizeof(uint32_t);
            mg_frame_alloc upload = mg_ring_alloc_raw(&v->frameRing, bytes, 16);
            memcpy(upload.cpuPtr, g_tv_vram.pixels, bytes);

            VkImageMemoryBarrier2 toTransfer = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .image = v->tvImage,
                .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
            };
            VkDependencyInfo dep1 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &toTransfer };
            vkCmdPipelineBarrier2(cmd, &dep1);

            VkBufferImageCopy region = {
                .bufferOffset = upload.dynamicOffset,
                .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .imageExtent = { TV_WIDTH, TV_HEIGHT, 1 }
            };
            vkCmdCopyBufferToImage(cmd, v->frameRing.buffer, v->tvImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

            VkImageMemoryBarrier2 toShader = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
                .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
                .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                .dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                .image = v->tvImage,
                .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
            };
            VkDependencyInfo dep2 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &toShader };
            vkCmdPipelineBarrier2(cmd, &dep2);
    }


    VkClearValue clearColor = { .color = {{ 0.10f, 0.11f, 0.13f, 1.0f }} }; // Fond gris foncé
    VkRenderingAttachmentInfo colorAttachment = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = sc->swapchainImageViews[imageIndex],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = clearColor
    };
   

    /*
    // 1. AVANT vkCmdBeginRendering : UNDEFINED -> COLOR_ATTACHMENT_OPTIMAL
    VkImageMemoryBarrier2 barrierToRender = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = 0,
        .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .image = sc->swapchainImages[imageIndex],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    VkDependencyInfo depToRender = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrierToRender
    };
    vkCmdPipelineBarrier2(cmd, &depToRender);

    mg_texture_transition(cmd, &v->depthTex, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    */

    // 1. AVANT vkCmdBeginRendering : Couleur ET Profondeur en un seul appel !
    VkImageMemoryBarrier2 Color_and_depth_barriers[2] = {
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .image = sc->swapchainImages[imageIndex],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        },
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            .srcAccessMask = 0,
            .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .image = sc->depthImage,
            .subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }
        }
    };

    VkDependencyInfo depToRender = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 2,
        .pImageMemoryBarriers = Color_and_depth_barriers
    };
    vkCmdPipelineBarrier2(cmd, &depToRender);

    // Supprime mg_texture_transition(cmd, &v->depthTex, ...); !

    VkRenderingAttachmentInfo depthAttachment = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = sc->depthImageView,
        .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .clearValue = { .depthStencil = { 1.0f, 0 } }
    };
    VkRenderingInfo renderingInfo = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, sc->swapchainExtent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachment,
        .pDepthAttachment = &depthAttachment
    };
    
    
    
    // 1. Vue depuis le soleil (ex: posé à 25m dans la direction du soleil, regardant l'origine)
   

    // Calcul du vecteur unité pointant VERS le soleil (convention de ton fragment shader)
    float cosEl = cosf(s_sunElevation);
    float sunDir[3] = {
        cosEl * sinf(s_sunAzimuth),
        sinf(s_sunElevation),
        cosEl * cosf(s_sunAzimuth)
    };

    mg_vec3_rot_xy(sunDir,sunDir,itf->level_time * 0.002f);
    mg_vec3_norm_len(sunDir,sunDir);
    float lightPos[3] = { sunDir[0] * 25.0f, sunDir[1] * 25.0f, sunDir[2] * 25.0f };
    float To[3]       = { 0.0f, 0.0f, 0.0f };
    float Up[3]       = { 0.0f, 1.0f, 0.0f };

    float lightView[16];
    mg_mat4_look_at(lightView, lightPos, To, Up);

    float lightProj[16];
    mg_mat4_ortho_vulkan(lightProj, -20.0f, 20.0f, -20.0f, 20.0f, 1.0f, 60.0f);
    mg_mat4_mul(ubo->lightSpaceMatrix, lightProj, lightView);

    // Calcul du ratio 4:3 (ou 16:10) centré pour que l'écran 8-bits ne soit pas déformé
        float winAspect = (float)sc->swapchainExtent.width / (float)sc->swapchainExtent.height;
        float tvAspect  = (float)TV_WIDTH / (float)TV_HEIGHT; // 1.6f (320/200)
        QuadPushConstants pc = { .pos = { 0.0f, 0.0f }, .scale = { 1.0f, 1.0f } };
        if (winAspect > tvAspect) {
            pc.scale[0] = tvAspect / winAspect; // Bandes noires à gauche/droite (Pillarbox)
        } else {
            pc.scale[1] = winAspect / tvAspect; // Bandes noires en haut/bas (Letterbox)
        }

        
        // Allouer le UBO global de la frame dans le Ring Buffer
        

        float aspect = (float)sc->swapchainExtent.width / (float)sc->swapchainExtent.height;
        mg_mat4_perspective_vk(ubo->proj, 1.0472f, aspect, 0.1f, 100.0f); // FOV 60°
        float eye[3] = { 0.0f, 0.6f, 2.4f }, center[3] = { 0.0f, 0.0f, 0.0f }, vup[3] = { 0.0f, 1.0f, 0.0f };
        mg_mat4_look_at(ubo->view, eye, center, vup);

        // Animation de rotation du cube
        static float angle = 0.0f;
        angle += 0.015f;
        float rotY[16], rotX[16];
        mg_mat4_rotate_y(rotY, angle);
        mg_mat4_rotate_x(rotX, angle * 0.6f);

        
        mg_mat4_mul(objPC.model, rotY, rotX);

        

        ubo->lightCount = 4;

        // Exemple : 4 torches chaudes autour de la scène (adapte les coordonnées selon l'échelle de ta scène)
        float flicker1 = 1.0f + 0.12f * sinf(itf->level_time * 7.3f);
        float flicker2 = 1.0f + 0.12f * cosf(itf->level_time * 6.1f);

        // Lumière 0 : Torche orange chaude
        ubo->lights[0] = (mg_PointLight){ { -4.5f, 2.0f, -2.0f, 18.0f }, { 1.0f, 0.55f, 0.15f, 18.0f * flicker1 } };
        // Lumière 1 : Torche ambrée
        ubo->lights[1] = (mg_PointLight){ {  4.5f, 2.0f, -2.0f, 18.0f }, { 1.0f, 0.60f, 0.20f, 18.0f * flicker2 } };
        // Lumière 2 : Lumière froide bleutée (contraste studio / clair de lune)
        ubo->lights[2] = (mg_PointLight){ { -4.5f, 2.0f,  2.0f, 18.0f }, { 0.35f, 0.65f, 1.0f, 14.0f } };
        // Lumière 3 : Torche chaude opposée
        ubo->lights[3] = (mg_PointLight){ {  4.5f, 2.0f,  2.0f, 18.0f }, { 1.0f, 0.50f, 0.15f, 18.0f * flicker1 } };

        //Je peux déplacer la caméra suivant 3 axes
        float fwd = 0.0f, right = 0.0f, up = 0.0f;
        if (itf->Keys[17].pressed) fwd   -= 1.0f;
        if (itf->Keys[31].pressed) fwd   += 1.0f;
        if (itf->Keys[32].pressed) right += 1.0f;
        if (itf->Keys[30].pressed) right -= 1.0f;
        if (itf->Keys[46].pressed) up    -= 1.0f;
        if (itf->Keys[18].pressed) up    += 1.0f;

    //Je peux bloquer le mouvement de la souris en appuyant sur la barre d'espace
        static bool spacetoggle = false;
        static float mousefactor = 1.0f;
        if (!itf->Keys[0x39].pressed & spacetoggle)
        {
            if(mousefactor > 0.0f)mousefactor = 0.0f;
            else mousefactor = 1.0f;
                spacetoggle = false;
        }
        else if (itf->Keys[0x39].pressed)spacetoggle = true;
        
    //La caméra est mise à jour
        mg_pga_camera_update(&v->cam3D, fwd, right, up, -itf->delta_smoothX*mousefactor , -itf->delta_smoothY*mousefactor , itf->base * 0.0f, itf->delta_time);
    
    //Le delta de la souris à été traité
        itf->delta_directX = itf->delta_directY = 0.0f;
    
    //On copie la caméra dans une matrice de vue
        mg_pga_camera_get_view(&v->cam3D, ubo->view);
       

    mg_render_pass_ctx pass3D;
    uint32_t curr = v->FrameCounter % 2;
    mg_drawshadowmap(cmd,v,objPC,globalOffset);
    mg_record_voxel_gi(cmd, v, v->FrameCounter, globalOffset,&pass3D,&objPC);
    mg_render_begin_pass(&pass3D, cmd, v->sig3D.pipelineLayout, v->globalSet, globalOffset);

    // 3. Passe PBR finale -> lit uShadowMap + voxelRadiance[curr]
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->sig3D.pipelineLayout,
                            2, 1, &v->shadowSets[curr], 0, NULL);
    
    vkCmdBeginRendering(cmd, &renderingInfo);

       
        
       
    
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_TV]);
        frame->pipeline_state = PIPELINE_USED;
        

        VkViewport viewport = { 0.0f, 0.0f, (float)sc->swapchainExtent.width, (float)sc->swapchainExtent.height, 0.0f, 1.0f };
        VkRect2D scissor = { {0, 0}, sc->swapchainExtent };
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        mg_layout_bind(cmd, &v->tvLayout, NULL);
        vkCmdPushConstants(cmd, v->tvLayout.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
        vkCmdDraw(cmd, 6, 1, 0, 0);


        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->sig3D.pipelineLayout,
                    2, 1, &v->shadowSets[curr], 0, NULL);

            /*sn_Interface* itf = mg_get();

            float dYaw = 0.0f, dPitch = 0.0f, panX = 0.0f, panY = 0.0f;
            if (itf->MouseBt[1].pressed) { // Clic droit maintenu (adapte l'index si besoin : 1 = droit, 2 = milieu)
                if (itf->Keys[42].pressed) { // LShift maintenu -> Pan de la cible
                    panX = itf->delta_directX * 200.0f;
                    panY = itf->delta_directY * 200.0f;
                } else {
                    dYaw   = -itf->delta_directX;
                    dPitch = -itf->delta_directY;
                }
            }

        mg_pga_camera_orbit(&v->cam3D, dYaw, dPitch, (float)itf->wheelDelta, panX, panY);
        itf->delta_directX = itf->delta_directY = 0.0f;

        mg_pga_camera_get_view(&v->cam3D, ubo->view);*/

        // Rendu unifié en 3 appels !
        /*mg_render_pass_ctx pass3D;
        mg_render_begin_pass(&pass3D, cmd, v->sig3D.pipelineLayout, v->globalSet, globalOffset);
        mg_render_bind_material(&pass3D, &v->cubeMaterial, &objPC);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_FINAL]);

        for (uint32_t i = 0; i < v->sponza.partCount; i++) {
            memcpy(objPC.model, v->sponza.parts[i].model, sizeof(float) * 16);
            vkCmdPushConstants(
                cmd,
                v->sig3D.pipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(ObjectPushConstants),
                &objPC
            );

            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &v->sponza.parts[i].mesh.vertexBuffer.handle, &offset);
            vkCmdBindIndexBuffer(cmd, v->sponza.parts[i].mesh.indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, v->sponza.parts[i].mesh.indexCount, 1, 0, 0, 0);
        }*/
        
        
        //vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_ALPHA]);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_FINAL]);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->sig3D.pipelineLayout, 
        0, 1, &v->globalSet, 1, &globalOffset);
        
        //mg_drawscene(cmd,v,&pass3D,objPC);
        int32_t last_matIdx = -2;
        for (uint32_t i = 0; i < v->sponza.partCount0; i++) {
            int32_t matIdx = v->sponza.parts_opaque[i].materialIndex;

            // 1. Binder la texture (set = 1) et récupérer la couleur de base du matériau
            if(matIdx != last_matIdx) {
                if (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount) {
                    mg_render_bind_material(&pass3D, &v->sponza.sponzaMaterials[matIdx], &objPC);
                } else {
                    mg_render_bind_material(&pass3D, &v->cubeMaterial, &objPC);
                }
                last_matIdx = matIdx;
            }   

            // 2. Mettre à jour la matrice model et envoyer les Push Constants
            // Dans ta boucle for (uint32_t i = 0; i < v->sponza.partCount; i++)
                // Dans ta boucle for (uint32_t i = 0; i < v->sponza.partCount; i++)
                memcpy(objPC.model, v->sponza.parts_opaque[i].model, sizeof(float) * 16);

                // Récupérer les facteurs PBR du matériau glTF (avec fallback 1.0f / 0.0f)
                float metallic  = 1.0f;
                float roughness = 1.0f;
                if (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount) {
                    metallic  = v->sponza.cpu_materials[matIdx].metallicFactor;
                    roughness = v->sponza.cpu_materials[matIdx].roughnessFactor;
                }
                objPC.params[0] = metallic;
                objPC.params[1] = roughness;
                objPC.params[3] = 0.5f;

                // Position de la caméra en espace monde (pour les reflets spéculaires)
                objPC.extra[0] = v->cam3D.pos[0];
                objPC.extra[1] = v->cam3D.pos[1];
                objPC.extra[2] = v->cam3D.pos[2];
                objPC.extra[3] = 1.0f;

            vkCmdPushConstants(
                cmd,
                v->sig3D.pipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(ObjectPushConstants),
                &objPC
            );

            // 3. Dessiner la primitive
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &v->sponza.parts_opaque[i].mesh.vertexBuffer.handle, &offset);
            vkCmdBindIndexBuffer(cmd, v->sponza.parts_opaque[i].mesh.indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, v->sponza.parts_opaque[i].mesh.indexCount, 1, 0, 0, 0);
        }

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_ALPHA]);
        
        for (uint32_t i = 0; i < v->sponza.partCount1; i++) {
            int32_t matIdx = v->sponza.parts_transparent[i].materialIndex;

            // 1. Binder la texture (set = 1) et récupérer la couleur de base du matériau
            if (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount) {
                mg_render_bind_material(&pass3D, &v->sponza.sponzaMaterials[matIdx], &objPC);
            } else {
                mg_render_bind_material(&pass3D, &v->cubeMaterial, &objPC);
            }

            // 2. Mettre à jour la matrice model et envoyer les Push Constants
            // Dans ta boucle for (uint32_t i = 0; i < v->sponza.partCount; i++)
                // Dans ta boucle for (uint32_t i = 0; i < v->sponza.partCount; i++)
                memcpy(objPC.model, v->sponza.parts_transparent[i].model, sizeof(float) * 16);

                // Récupérer les facteurs PBR du matériau glTF (avec fallback 1.0f / 0.0f)
                float metallic  = 1.0f;
                float roughness = 1.0f;
                if (matIdx >= 0 && (uint32_t)matIdx < v->sponza.sponzaMaterialCount) {
                    metallic  = v->sponza.cpu_materials[matIdx].metallicFactor;
                    roughness = v->sponza.cpu_materials[matIdx].roughnessFactor;
                }
                objPC.params[0] = metallic;
                objPC.params[1] = roughness;
                objPC.params[2] = v->sponza.cpu_materials[matIdx].transmissionFactor;

                // Position de la caméra en espace monde (pour les reflets spéculaires)
                objPC.extra[0] = v->cam3D.pos[0];
                objPC.extra[1] = v->cam3D.pos[1];
                objPC.extra[2] = v->cam3D.pos[2];
                objPC.extra[3] = 1.0f;

            vkCmdPushConstants(
                cmd,
                v->sig3D.pipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(ObjectPushConstants),
                &objPC
            );

            // 3. Dessiner la primitive
            VkDeviceSize offset = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &v->sponza.parts_transparent[i].mesh.vertexBuffer.handle, &offset);
            vkCmdBindIndexBuffer(cmd, v->sponza.parts_transparent[i].mesh.indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(cmd, v->sponza.parts_transparent[i].mesh.indexCount, 1, 0, 0, 0);
        }
                        
        
        
        
        
        
        //mg_mesh_draw(cmd, &v->cubeMesh);

        // _ça c'est la grille

        objPC.params[0] = 1.0f;
        objPC.params[1] = 50.0f;
        vkCmdPushConstants(
                cmd,
                v->sig3D.pipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(ObjectPushConstants),
                &objPC
            );
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[PIPELINE_GRID]);
        vkCmdDraw(cmd, 6, 1, 0, 0);

        // --> Dessin des fenêtres ImGui !
        mg_gui_render(cmd);
    
        vkCmdEndRendering(cmd);

        // 3. APRÈS vkCmdEndRendering (et AVANT vkEndCommandBuffer) : COLOR_ATTACHMENT_OPTIMAL -> PRESENT_SRC_KHR
        VkImageMemoryBarrier2 barrierToPresent = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
            .dstAccessMask = 0,
            .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            .image = sc->swapchainImages[imageIndex],
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        };
        VkDependencyInfo depToPresent = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers = &barrierToPresent
        };
        vkCmdPipelineBarrier2(cmd, &depToPresent);










    vkEndCommandBuffer(cmd);

    // 6. Soumission à la GPU Queue en passant frame->inFlightFence !
    VkCommandBufferSubmitInfo cmdSubmitInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = cmd
    };
    VkSemaphoreSubmitInfo waitSemInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = frame->imageAvailableSem,
        .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
    };
    VkSemaphoreSubmitInfo signalSemInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = sc->renderFinishedSems[imageIndex],
        .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT
    };
    VkSubmitInfo2 submitInfo = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &waitSemInfo,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &cmdSubmitInfo,
        .signalSemaphoreInfoCount = 1,
        .pSignalSemaphoreInfos = &signalSemInfo
    };

    // Le GPU signalera frame->inFlightFence dès qu'il aura fini ce CommandBuffer
    vkQueueSubmit2(v->graphicsQueue, 1, &submitInfo, frame->inFlightFence);

    // 7. Présentation à l'écran
    VkPresentInfoKHR presentInfo = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &sc->renderFinishedSems[imageIndex],
        .swapchainCount = 1,
        .pSwapchains = &sc->swapchain,
        .pImageIndices = &imageIndex
    };

    res = vkQueuePresentKHR(v->graphicsQueue, &presentInfo);
    if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
        mg_swapchain_recreate(v, sc, win_width, win_height);
    }

    // 8. Passer à la frame suivante (0 -> 1 -> 0 -> 1...) SANS vkQueueWaitIdle !
    v->currentFrame = (v->currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;
    v->FrameCounter++;
}

/*
void mg_vulkan_next_frame_ex(uint32_t win_width, uint32_t win_height)
{
    pinterface = mg_tick();
    mg_vulkan* v = &V;
    mg_swapchain* sc = &Vswapchain;

    // 1. Fenêtre minimisée : éviter de rendre dans une surface 0x0
    if (win_width == 0 || win_height == 0) {
        Sleep(10); // Évite de consommer 100% d'un cœur CPU pendant la minimisation
        return;
    }

    // 2. Détection anticipée d'un changement de taille côté Windows
    if (win_width != sc->swapchainExtent.width || win_height != sc->swapchainExtent.height) {
        mg_recreate_swapchain(v, sc, win_width, win_height);
        return;
    }

    // 3. Acquisition de la prochaine image disponible dans la Swapchain
    uint32_t imageIndex = 0;
    VkResult res = vkAcquireNextImageKHR(
        v->device,
        sc->swapchain,
        UINT64_MAX,
        sc->imageAvailableSem,
        VK_NULL_HANDLE,
        &imageIndex
    );

    if (res == VK_ERROR_OUT_OF_DATE_KHR) {
        mg_recreate_swapchain(v, sc, win_width, win_height);
        return;
    }

    // 4. Préparation de l'interface ImGui (CPU)
    mg_gui_new_frame();
    mg_gui_draw_ui();

    // 5. Début de l'enregistrement du CommandBuffer
    VkCommandBuffer cmd = Vframe.commandBuffer; // Ou ton commandBuffer actif
    vkResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vkBeginCommandBuffer(cmd, &beginInfo);

    // 6. Barrière Synchronization2 : UNDEFINED -> COLOR_ATTACHMENT_OPTIMAL
    VkImageMemoryBarrier2 barrierToRender = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        .srcAccessMask = 0,
        .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .image = sc->swapchainImages[imageIndex],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    VkDependencyInfo depToRender = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrierToRender
    };
    vkCmdPipelineBarrier2(cmd, &depToRender);

    // 7. Dynamic Rendering : Effacement du fond + Dessin d'ImGui
    VkClearValue clearColor = { .color = {{ 0.10f, 0.11f, 0.13f, 1.0f }} }; // Fond gris foncé
    VkRenderingAttachmentInfo colorAttachment = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = sc->swapchainImageViews[imageIndex],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = clearColor
    };
    VkRenderingInfo renderingInfo = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, sc->swapchainExtent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachment
    };

    vkCmdBeginRendering(cmd, &renderingInfo);














   
    
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->tvPipeline);

                    VkViewport viewport = { 0.0f, 0.0f, (float)sc->swapchainExtent.width, (float)sc->swapchainExtent.height, 0.0f, 1.0f };
                    VkRect2D scissor = { {0, 0}, sc->swapchainExtent };
                    vkCmdSetViewport(cmd, 0, 1, &viewport);
                    vkCmdSetScissor(cmd, 0, 1, &scissor);

                    mg_layout_bind(cmd, &v->tvLayout, NULL);

                    // Calcul du ratio 4:3 (ou 16:10) centré pour que l'écran 8-bits ne soit pas déformé
                    float winAspect = (float)sc->swapchainExtent.width / (float)sc->swapchainExtent.height;
                    float tvAspect  = (float)TV_WIDTH / (float)TV_HEIGHT; // 1.6f (320/200)
                    QuadPushConstants pc = { .pos = { 0.0f, 0.0f }, .scale = { 1.0f, 1.0f } };
                    if (winAspect > tvAspect) {
                        pc.scale[0] = tvAspect / winAspect; // Bandes noires à gauche/droite (Pillarbox)
                    } else {
                        pc.scale[1] = winAspect / tvAspect; // Bandes noires en haut/bas (Letterbox)
                    }

                    vkCmdPushConstants(cmd, v->tvLayout.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), &pc);
                    vkCmdDraw(cmd, 6, 1, 0, 0);
















        
    
    
    // --> Dessin des fenêtres ImGui !
    mg_gui_render(cmd);
    
    vkCmdEndRendering(cmd);

    // 8. Barrière Synchronization2 : COLOR_ATTACHMENT_OPTIMAL -> PRESENT_SRC_KHR
    VkImageMemoryBarrier2 barrierToPresent = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        .image = sc->swapchainImages[imageIndex],
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    VkDependencyInfo depToPresent = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrierToPresent
    };
    vkCmdPipelineBarrier2(cmd, &depToPresent);

    vkEndCommandBuffer(cmd);

    // 9. Soumission à la Graphics Queue (Synchronization2)
    VkCommandBufferSubmitInfo cmdSubmitInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = cmd
    };
    VkSemaphoreSubmitInfo waitSemInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = sc->imageAvailableSem,
        .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
    };
    VkSemaphoreSubmitInfo signalSemInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = sc->renderFinishedSem,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT
    };
    VkSubmitInfo2 submitInfo = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &waitSemInfo,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &cmdSubmitInfo,
        .signalSemaphoreInfoCount = 1,
        .pSignalSemaphoreInfos = &signalSemInfo
    };

    vkQueueSubmit2(v->graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);

    // 10. Présentation à l'écran
    VkPresentInfoKHR presentInfo = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &sc->renderFinishedSem,
        .swapchainCount = 1,
        .pSwapchains = &sc->swapchain,
        .pImageIndices = &imageIndex
    };

    res = vkQueuePresentKHR(v->graphicsQueue, &presentInfo);
    if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
        mg_recreate_swapchain(v, sc, win_width, win_height);
    }

    // Attente simple pour synchroniser la frame suivante (remplaçable par une VkFence plus tard)
    vkQueueWaitIdle(v->graphicsQueue);
}*/ 



