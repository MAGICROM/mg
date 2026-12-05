#include "mg_vulkan.h"
#include "mg_gui.h"
#include "mg_interface.h"
#include "mg_frame_ring.h"

#include "mg_ram.h"

mg_vulkan V = {0};
mg_swapchain Vswapchain;

// ============================================================================
// 1. OUVERTURE DE L'INSTANCE (MULTIPLATEFORME)
// ============================================================================

static void mg_init_imgui_vulkan(mg_vulkan* v, mg_swapchain* sc)
{
    // 1. Création d'un DescriptorPool large pour ImGui
    VkDescriptorPoolSize pool_sizes[] = {
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 100 }
    };

    VkDescriptorPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
        .maxSets = 100,
        .poolSizeCount = 1,
        .pPoolSizes = pool_sizes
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

void mg_vulkan_open(void)
{
    mg_vulkan* v = &V;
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
    };

    VkInstanceCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &appInfo,
        .enabledExtensionCount = sizeof(extensions) / sizeof(extensions[0]),
        .ppEnabledExtensionNames = extensions
    };

    if (vkCreateInstance(&createInfo, nullptr, &v->instance) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation VkInstance\n");
        exit(1);
    }
}

void mg_vulkan_close(void)
{
    mg_vulkan* v = &V;

    if (v->device != VK_NULL_HANDLE) {
        // 1. TOUJOURS attendre le GPU en tout premier !
        vkDeviceWaitIdle(v->device);

        // 2. Détruire les ressources liées aux frames, la swapchain et tes objets TV
        mg_frames_destroy(v);
        mg_swapchain_destroy(&Vswapchain);
        // Appelle mg_tv_close(v) ici si ce n'est pas déjà fait juste avant mg_close_vulkan()

        // 3. Détruire ImGui et son DescriptorPool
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

    VkDeviceCreateInfo deviceInfo = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features13,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queueCreateInfo,
        .enabledExtensionCount = 1,
        .ppEnabledExtensionNames = deviceExtensions
    };

    if (vkCreateDevice(v->carte_graphique, &deviceInfo, nullptr, &v->device) != VK_SUCCESS) {
        fprintf(stderr, "Echec creation VkDevice\n");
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
    mg_vulkan* v = &V;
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
    // Si la fenêtre est minimisée (taille 0x0), on met le rendu en pause
    if (width == 0 || height == 0) return;

    vkDeviceWaitIdle(v->device);
    mg_swapchain_destroy(sc);
    mg_swapchain_create(v, sc, width, height);
}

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
}


void mg_swapchain_destroy(mg_swapchain* sc)
{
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

void mg_frames_init(mg_vulkan* v) {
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

void mg_create_depth_buffer(mg_vulkan* v, mg_swapchain* sc) {
    sc->depthFormat = VK_FORMAT_D32_SFLOAT; // Format float 32 bits standard supporté partout

    // 1. Création de la VkImage de profondeur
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

    // 2. Liaison mémoire dans ton tas VRAM dédié au redimensionnement (ou allocation dédiée)
    mg_heap_bind_image(&v->swapchainDepthHeap, sc->depthImage, NULL);

    // 3. Création de la VkImageView (Aspect = DEPTH_BIT)
    VkImageViewCreateInfo viewInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = sc->depthImage,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = sc->depthFormat,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, // <-- Important : DEPTH_BIT et non COLOR_BIT
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1
        }
    };
    vkCreateImageView(v->device, &viewInfo, NULL, &sc->depthImageView);
}

void mg_destroy_depth_buffer(mg_vulkan* v, mg_swapchain* sc) {
    if (sc->depthImageView) vkDestroyImageView(v->device, sc->depthImageView, NULL);
    if (sc->depthImage) vkDestroyImage(v->device, sc->depthImage, NULL);
    mg_heap_reset(&v->swapchainDepthHeap); // Remet l'offset du tas à 0 pour la prochaine taille !
    sc->depthImageView = VK_NULL_HANDLE;
    sc->depthImage = VK_NULL_HANDLE;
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
    mg_vulkan* v = &V;
    mg_swapchain_create(v,&Vswapchain,w,h);
    mg_init_imgui_vulkan(v, &Vswapchain);
    mg_frames_init(v);
    mg_tv_init(v, Vswapchain.swapchainFormat);
}

void mg_vulkan_ending(void)
{
    mg_vulkan* v = &V;
    mg_tv_close(v);
}

sn_Interface *pinterface;
typedef struct {
    float pos[2];   // wfX, wfY
    float scale[2]; // aspectH, aspectV
} QuadPushConstants;

typedef struct {
    VkDescriptorSetLayout descSetLayout;
    VkDescriptorSet descSet;
    VkPipelineLayout pipelineLayout;
    VkPipeline pipeline;
} mg_quad_pipeline;

bool mg_init_3d_demo(mg_vulkan* v, mg_swapchain* sc);
void mg_tv_init(mg_vulkan* v, VkFormat swapchainFormat) {
    
    
    
    // 1. Initialisation des 4 tas mémoire GPU
    mg_heap_init(&v->vramBufferHeap, v->carte_graphique, v->device, 32 * 1024 * 1024, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    mg_heap_init_for_textures(&v->vramTextureHeap, v->carte_graphique, v->device, 64 * 1024 * 1024);
    mg_heap_init_for_depth(&v->swapchainDepthHeap, v->carte_graphique, v->device, 32 * 1024 * 1024);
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
        .colorFormat = swapchainFormat,
        .enableBlend = true
    };
    v->pipelines[0] = mg_pipeline_create(v->device, &pipeDesc);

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

    mg_init_3d_demo(v,&Vswapchain);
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

bool mg_init_3d_demo(mg_vulkan* v, mg_swapchain* sc) {
    
    mg_pga_camera_init(&v->cam3D, 0.0f, 0.5f, 2.5f);
    
    // 1. Créer les heaps (4 Mo pour les meshes HOST_VISIBLE, 16 Mo pour le Depth Buffer)
    mg_heap_init(&v->meshHeap, v->carte_graphique, v->device, 4 * 1024 * 1024,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    mg_heap_init_for_depth(&v->depthHeap, v->carte_graphique, v->device, 16 * 1024 * 1024);

    // 2. Créer la texture Depth Buffer (pense à la recréer dans mg_recreate_swapchain si la fenêtre change de taille !)
    mg_texture_desc depthDesc = {
        .width = sc->swapchainExtent.width,
        .height = sc->swapchainExtent.height,
        .format = VK_FORMAT_D32_SFLOAT,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
    };
    mg_texture_create(&v->depthHeap, &depthDesc, &v->depthTex);

    // 3. Générer le cube 3D
    mg_mesh_create_cube(&v->meshHeap, &v->cubeMesh);

    // 4. Créer la Signature 3D (Set 0 = Global UBO dynamique, Set 1 = Texture Albedo)
   
    mg_set_binding_desc set0Desc = { .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, .stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT };
    mg_set_binding_desc set1Desc = { .binding = 0, .type = MG_SLOT_TEXTURE_2D,  .stages = VK_SHADER_STAGE_FRAGMENT_BIT };
    mg_set_layout_create(v->device, &set0Desc, 1, &v->sets[0]);
    mg_set_layout_create(v->device, &set1Desc, 1, &v->sets[1]);

    mg_signature_create(v->device, v->sets, 2, sizeof(mg_object_push_constants),
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, &v->sig3D);

    // Instancier Set 0 (lié à v->frameRing)
    mg_binding_write globalWrite = { .binding = 0, .type = MG_SLOT_DYNAMIC_UBO, .range = sizeof(mg_global_frame_ubo) };
    v->globalSet3D = mg_descriptor_create(v->device, v->imguiPool, &v->frameRing, v->sets, &globalWrite, 1);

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
        .cullMode = VK_CULL_MODE_NONE,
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
    v->pipe3D = mg_pipeline_create(v->device, &pipeDesc);
    vkDestroyShaderModule(v->device, vertMod, NULL);
    vkDestroyShaderModule(v->device, fragMod, NULL);

    // 6. Créer le Matériau du cube (on lui passe la vue et le sampler de ta mire TV !)
    mg_binding_write matWrite = {
        .binding = 0, .type = MG_SLOT_TEXTURE_2D,
        .imageView = v->tvImageView, .sampler = v->tvSampler // Adapte avec les noms exacts de ta vue/sampler TV
    };
    mg_material_create(v->device, v->imguiPool, "CubeMire", v->pipe3D, &v->sig3D, &matWrite, 1, &v->cubeMaterial);

    return true;
}

void mg_destroy_3d_demo(mg_vulkan* v) {
    if (!v || v->device == VK_NULL_HANDLE) return;

    // 1. S'assurer que le GPU a terminé tout travail en cours
    vkDeviceWaitIdle(v->device);

    // 2. Détruire le Pipeline 3D
    if (v->pipe3D != VK_NULL_HANDLE) {
        vkDestroyPipeline(v->device, v->pipe3D, NULL);
        v->pipe3D = VK_NULL_HANDLE;
    }

    // 3. Nettoyer la référence du Matériau et détruire la Signature (PipelineLayout)
    memset(&v->cubeMaterial, 0, sizeof(v->cubeMaterial));
    mg_signature_destroy(v->device, &v->sig3D);
    v->globalSet3D = VK_NULL_HANDLE;

    mg_set_layout_destroy(v->device, &v->sets[0]);
    mg_set_layout_destroy(v->device, &v->sets[1]);

    // 4. Détruire les ressources géométriques et textures (Buffers, Images, ImageViews)
    mg_mesh_destroy(v->device, &v->cubeMesh);
    mg_texture_destroy(v->device, &v->depthTex);

    // 5. Libérer les Heaps VRAM (vkFreeMemory)
    mg_heap_destroy(&v->depthHeap);
    mg_heap_destroy(&v->meshHeap);
}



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
        .colorFormat = Vswapchain.swapchainFormat,
        .enableBlend = true
    };

    VkPipeline newPipe = mg_pipeline_create(v->device, &pipeDesc);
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

// ============================================================================
// NEXT FRAME
// ============================================================================
void mg_gui_draw_shader_editor(mg_vulkan* v);


void mg_vulkan_next_frame(uint32_t win_width, uint32_t win_height) {
    mg_vulkan* v = &V;
    mg_swapchain* sc = &Vswapchain;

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

    // 3. IMPORTANT : Ne réinitialiser la Fence qu'APRÈS le test OUT_OF_DATE_KHR !
    // (Sinon, si on fait un return anticipé au-dessus, la fence resterait non-signalée et bloquerait au tour suivant)
    vkResetFences(v->device, 1, &frame->inFlightFence);

    // 4. Réinitialiser le curseur de la tranche Ring Buffer correspondant à cette frame
    mg_ring_begin_frame(&v->frameRing, v->currentFrame);
                                          














    // 5. Préparation UI & Enregistrement des commandes dans frame->commandBuffer
    mg_tick();
    mg_gui_new_frame();
    mg_gui_draw_ui();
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
    VkRenderingInfo renderingInfo = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = { {0, 0}, sc->swapchainExtent },
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachment
    };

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

VkRenderingAttachmentInfo depthAttachment = {
    .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
    .imageView = v->depthTex.view,
    .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
    .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
    .clearValue = { .depthStencil = { 1.0f, 0 } }
};

       
        

                vkCmdBeginRendering(cmd, &renderingInfo);

   
    
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, v->pipelines[0]);
                    frame->pipeline_state = PIPELINE_USED;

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
  
    
    
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
        
       

                                        // Allouer le UBO global de la frame dans le Ring Buffer
                                uint32_t globalOffset = 0;
                                mg_global_frame_ubo* ubo = MG_RING_PUSH_UBO(&v->frameRing, mg_global_frame_ubo, &globalOffset);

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

                                mg_object_push_constants objPC = { .color = { 1.0f, 1.0f, 1.0f, 1.0f } };
                                mg_mat4_mul(objPC.model, rotY, rotX);

                                /*sn_Interface* itf = mg_get();
        
                                float fwd = 0.0f, right = 0.0f, up = 0.0f;
                                if (itf->Keys[17].pressed) fwd   += 1.0f;
                                if (itf->Keys[31].pressed) fwd   -= 1.0f;
                                if (itf->Keys[32].pressed) right += 1.0f;
                                if (itf->Keys[30].pressed) right -= 1.0f;
                                if (itf->Keys[46].pressed) up    += 1.0f;
                                if (itf->Keys[18].pressed) up    -= 1.0f;

                                mg_pga_camera_update(&v->cam3D, fwd, right, up, itf->radX , itf->radY , itf->delta_time);
                                itf->radX = itf->radY = 0.0f;
                                mg_pga_camera_get_view(&v->cam3D, ubo->view);*/

                                sn_Interface* itf = mg_get();

                                float dYaw = 0.0f, dPitch = 0.0f, panX = 0.0f, panY = 0.0f;
                                if (itf->MouseBt[1].pressed) { // Clic droit maintenu (adapte l'index si besoin : 1 = droit, 2 = milieu)
                                    if (itf->Keys[42].pressed) { // LShift maintenu -> Pan de la cible
                                        panX = itf->radX * 200.0f;
                                        panY = itf->radY * 200.0f;
                                    } else {
                                        dYaw   = -itf->radX;
                                        dPitch = -itf->radY;
                                    }
                                }

                                mg_pga_camera_orbit(&v->cam3D, dYaw, dPitch, (float)itf->wheelDelta, panX, panY);
                                itf->radX = itf->radY = 0.0f;

                                mg_pga_camera_get_view(&v->cam3D, ubo->view);

                                // Rendu unifié en 3 appels !
                                mg_render_pass_ctx pass3D;
                                mg_render_begin_pass(&pass3D, cmd, v->sig3D.pipelineLayout, v->globalSet3D, globalOffset);
                                mg_render_bind_material(&pass3D, &v->cubeMaterial, &objPC);
                                mg_mesh_draw(cmd, &v->cubeMesh);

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



