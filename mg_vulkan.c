#include "mg_vulkan.h"
#include "mg_gui.h"
#include "mg_interface.h"

mg_vulkan V = {0};
mg_swapchain Vswapchain;
mg_frame Vframe;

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

void mg_open_vulkan(void)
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

// ============================================================================
// 2. INITIALISATION GPU + DEVICE + COMMAND POOL (INTERNE)
// ============================================================================

static void mg_init_device_and_pool(mg_vulkan* v)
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
void mg_attach_win32(HWND hwnd)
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
    mg_init_device_and_pool(v);
}
#endif

// ============================================================================
// 4. SWAPCHAIN & FRAME
// ============================================================================

static void mg_recreate_swapchain(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height)
{
    // Si la fenêtre est minimisée (taille 0x0), on met le rendu en pause
    if (width == 0 || height == 0) return;

    vkDeviceWaitIdle(v->device);
    mg_destroy_swapchain(sc);
    mg_create_swapchain(v, sc, width, height);
}

void mg_create_swapchain(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height)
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
        }
        free(sc->swapchainImageViews);
        free(sc->swapchainImages);
        vkDestroySwapchainKHR(v->device, oldSwapchain, nullptr);
    }

    vkGetSwapchainImagesKHR(v->device, sc->swapchain, &sc->imageCount, nullptr);
    sc->swapchainImages = malloc(sizeof(VkImage) * sc->imageCount);
    sc->swapchainImageViews = malloc(sizeof(VkImageView) * sc->imageCount);
    vkGetSwapchainImagesKHR(v->device, sc->swapchain, &sc->imageCount, sc->swapchainImages);

    for (uint32_t i = 0; i < sc->imageCount; i++) {
        VkImageViewCreateInfo viewInfo = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = sc->swapchainImages[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = sc->swapchainFormat,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        };
        vkCreateImageView(v->device, &viewInfo, nullptr, &sc->swapchainImageViews[i]);
    }

    if (sc->imageAvailableSem == VK_NULL_HANDLE) {
        VkSemaphoreCreateInfo semInfo = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(v->device, &semInfo, nullptr, &sc->imageAvailableSem);

vkCreateSemaphore(v->device, &semInfo, nullptr, &sc->renderFinishedSem);
}
}
void mg_init_frame(mg_vulkan* v, mg_frame* fr)
{
    memset(fr, 0, sizeof(mg_frame));
    VkCommandBufferAllocateInfo allocInfo = {
    .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
    .commandPool = v->commandPool,
    .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
    .commandBufferCount = 1
    };
    vkAllocateCommandBuffers(v->device, &allocInfo, &fr->commandBuffer);
}
// ============================================================================
// 5. NETTOYAGE
// ============================================================================
void mg_destroy_swapchain(mg_swapchain* sc)
{
    if (!sc || sc->device == VK_NULL_HANDLE) return;
    vkDeviceWaitIdle(sc->device);
    if (sc->renderFinishedSem) vkDestroySemaphore(sc->device, sc->renderFinishedSem, nullptr);
    if (sc->imageAvailableSem) vkDestroySemaphore(sc->device, sc->imageAvailableSem, nullptr);
    for (uint32_t i = 0; i < sc->imageCount; i++) {
    vkDestroyImageView(sc->device, sc->swapchainImageViews[i], nullptr);
    }
    free(sc->swapchainImageViews);
    free(sc->swapchainImages);
    if (sc->swapchain) vkDestroySwapchainKHR(sc->device, sc->swapchain, nullptr);
    memset(sc, 0, sizeof(mg_swapchain));
}

void mg_close_vulkan(void)
{
    mg_destroy_swapchain(&Vswapchain);
    
    mg_vulkan* v = &V;

    if (v->device != VK_NULL_HANDLE) {
        // 1. Attendre que le GPU ait fini tout travail en cours
        vkDeviceWaitIdle(v->device);

        // 2. Détruire ImGui et son DescriptorPool AVANT le device
        if (v->imguiPool != VK_NULL_HANDLE) {
            mg_gui_shutdown_vulkan();
            vkDestroyDescriptorPool(v->device, v->imguiPool, NULL);
        }

        // 3. Détruire le CommandPool (et ta swapchain/sémaphores si ce n'est pas déjà fait)
        if (v->commandPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(v->device, v->commandPool, NULL);
        }

        // 4. Enfin, détruire le VkDevice lui-même
        vkDestroyDevice(v->device, NULL);
    }

    // 5. Détruire la surface et l'instance en tout dernier
    if (v->surface != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(v->instance, v->surface, NULL);
    }
    if (v->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(v->instance, NULL);
    }

    memset(v, 0, sizeof(mg_vulkan));
}

void mg_vulkan_startup(uint32_t w,uint32_t h)
{
    mg_vulkan* v = &V;
    mg_create_swapchain(v,&Vswapchain,w,h);
    mg_init_frame(v,&Vframe);
    mg_init_imgui_vulkan(v, &Vswapchain);
}

sn_Interface *pifc;
void mg_vulkan_next_frame(uint32_t win_width, uint32_t win_height)
{
    pifc = mg_tick();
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
}
