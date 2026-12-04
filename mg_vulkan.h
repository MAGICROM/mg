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
#include "mg_gpu_heap.h"
#include "mg_layout.h"
#include "mg_pipeline.h"



#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
    #define nullptr ((void*)0)
#endif

// ============================================================================
// STRUCTURES
// ============================================================================

typedef struct {
    VkCommandBuffer commandBuffer; // Alloué depuis v->commandPool (géré par le driver)
    VkSemaphore imageAvailableSem; // Objet de synchro driver
    VkSemaphore renderFinishedSem; // Objet de synchro driver
    VkFence inFlightFence;         // Objet de synchro driver
} mg_frame_data;

typedef struct {
    VkInstance          instance;
    VkSurfaceKHR        surface;
    VkPhysicalDevice    carte_graphique;
    VkDevice            device;
    VkQueue             graphicsQueue;
    VkCommandPool       commandPool;

    uint32_t            graphicsQueueFamily; // Sauvegarde familyIndex lors de mg_init_device_and_pool
    VkDescriptorPool    imguiPool;   // Pool dédié à ImGui
    mg_gpu_heap         swapchainDepthHeap;  
    mg_gpu_heap         vramHeap;
    mg_gpu_heap         stagingLoadHeap;

    mg_frame_data frames[MAX_FRAMES_IN_FLIGHT];
    uint32_t currentFrame;
    
    //TV Test
    mg_gpu_heap vramBufferHeap;
    mg_gpu_heap vramTextureHeap;
    mg_gpu_heap uploadHeap;
    mg_frame_ring frameRing;
    VkImage tvImage;
    VkImageView tvImageView;
    VkSampler tvSampler;
    mg_shader_layout tvLayout;
    VkPipeline tvPipeline;

} mg_vulkan;

typedef struct {
    VkDevice            device;
    VkSwapchainKHR      swapchain;
    VkExtent2D          swapchainExtent;
    VkFormat            swapchainFormat;
    uint32_t            imageCount;
    VkImage             *swapchainImages;
    VkImageView         *swapchainImageViews;
    
    VkFormat            depthFormat;
    VkImage             depthImage;
    VkImageView         depthImageView;
    
    VkSemaphore         imageAvailableSem;
    VkSemaphore         renderFinishedSem;
} mg_swapchain_ex;

typedef struct {
    VkDevice            device;
    VkSwapchainKHR      swapchain;
    VkExtent2D          swapchainExtent;
    VkFormat            swapchainFormat;
    uint32_t            imageCount;
    VkImage             *swapchainImages;
    VkImageView         *swapchainImageViews;
    
    VkFormat            depthFormat;
    VkImage             depthImage;
    VkImageView         depthImageView;
} mg_swapchain;

typedef struct {
    uint32_t            width, height;
    float               r, g, b;
    uint32_t            currentImageIndex;
    VkCommandBuffer     commandBuffer;
} mg_frame;

typedef struct {
    VkBuffer src, dst;
    VkDeviceSize size;
} BufferCopyCtx;

typedef struct {
    VkBuffer srcBuffer;
    VkImage dstImage;
    uint32_t width, height;
} ImageCopyCtx;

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

void mg_create_depth_buffer(mg_vulkan* v, mg_swapchain* sc);
void mg_destroy_depth_buffer(mg_vulkan* v, mg_swapchain* sc);
static void mg_immediate_submit(mg_vulkan* v, void (*record_fn)(VkCommandBuffer cmd, void* userData), void* userData);
bool mg_vram_create_buffer(mg_vulkan* v, const void* data, VkDeviceSize size,
                           VkBufferUsageFlags usage, VkBuffer* outVramBuffer);
bool mg_vram_create_texture(mg_vulkan* v, const void* rgbaPixels, uint32_t width, uint32_t height,
                            VkImage* outImage, VkImageView* outView);
void mg_init_frame(mg_vulkan* v, mg_frame* fr);
void mg_init_frames(mg_vulkan* v);

