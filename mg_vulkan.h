// mg_vulkan.h

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    #define VK_USE_PLATFORM_WIN32_KHR
#elif defined(__linux__)
    #define VK_USE_PLATFORM_WAYLAND_KHR
#endif

#include <vulkan/vulkan.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
    #define nullptr ((void*)0)
#endif

// ============================================================================
// STRUCTURES
// ============================================================================

typedef struct {
    VkInstance          instance;
    VkSurfaceKHR        surface;
    VkPhysicalDevice    carte_graphique;
    VkDevice            device;
    VkQueue             graphicsQueue;
    VkCommandPool       commandPool;

    uint32_t            graphicsQueueFamily; // Sauvegarde familyIndex lors de mg_init_device_and_pool
    VkDescriptorPool imguiPool;   // Pool dédié à ImGui
} mg_vulkan;

typedef struct {
    VkDevice            device;
    VkSwapchainKHR      swapchain;
    VkExtent2D          swapchainExtent;
    VkFormat            swapchainFormat;
    uint32_t            imageCount;
    VkImage             *swapchainImages;
    VkImageView         *swapchainImageViews;
    VkSemaphore         imageAvailableSem;
    VkSemaphore         renderFinishedSem;
} mg_swapchain;

typedef struct {
    uint32_t            width, height;
    float               r, g, b;
    uint32_t            currentImageIndex;
    VkCommandBuffer     commandBuffer;
} mg_frame;

void mg_open_vulkan(void);
static void mg_init_device_and_pool(mg_vulkan* v);
#ifdef _WIN32
void mg_attach_win32(HWND hwnd);
#endif
void mg_create_swapchain(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height);
void mg_init_frame(mg_vulkan* v, mg_frame* fr);
void mg_destroy_swapchain(mg_swapchain* sc);
void mg_close_vulkan(void);

void mg_vulkan_startup(uint32_t w,uint32_t h);
void mg_vulkan_next_frame(uint32_t w,uint32_t h);

