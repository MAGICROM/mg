#ifndef MG_VULKAN_H
#define MG_VULKAN_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    void mg_vulkan_attach_win32(HWND hwnd);
    #define VK_USE_PLATFORM_WIN32_KHR
#elif defined(__linux__)
    #define VK_USE_PLATFORM_WAYLAND_KHR
#endif

// mg_vulkan.h
#include <vulkan/vulkan.h>

#include "mg_layout.h"
#include "mg_material.h"
#include "mg_pipeline.h"
#include "mg_voxel3d.h"
#include "mg_gpu_heap.h"

#include "mg_mesh.h"
#include "mg_pga.h"
#include "mg_gui.h"
#include "mg_interface.h"
#include "mg_frame_ring.h"
#include "mg_ram.h"

#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
    #define nullptr ((void*)0)
#endif

typedef enum hot_shader{
    PIPELINE_NONE = 0,
    PIPELINE_USED,
    PIPELINE_LIST_MODIFIED
} plState;

// ============================================================================
// STRUCTURES
// ============================================================================

typedef struct mg_frame_data{
    VkCommandBuffer commandBuffer; // Alloué depuis v->commandPool (géré par le driver)
    VkSemaphore imageAvailableSem; // Objet de synchro driver
    VkFence inFlightFence;         // Objet de synchro driver
    plState pipeline_state;
} mg_frame_data;

enum pipeline_entity{
    PIPELINE_TV = 0,
    PIPELINE_GRID,
    PIPELINE_ALPHA,
    PIPELINE_SHADOWMAP,
    PIPELINE_SHADOWMAP_ALPHA,
    PIPELINE_MIPMAP_VOXEL,
    PIPELINE_COMPUTE_VOXEL,
    PIPELINE_VOXELIZE,
    PIPELINE_FINAL
};

struct mg_voxel_radiance;

typedef struct mg_vulkan_instance{
    uint32_t            FrameCounter;
    
    VkInstance          instance;
    VkSurfaceKHR        surface;
    VkPhysicalDevice    carte_graphique;
    VkDevice            device;
    VkQueue             graphicsQueue;
    VkCommandPool       commandPool;

    uint32_t            graphicsQueueFamily; // Sauvegarde familyIndex lors de mg_init_device_and_pool
    VkDescriptorPool    imguiPool;   // Pool dédié à ImGui
    VkDescriptorPool    descriptorPool; //Pool du moteur

    //Mémoire
    mg_gpu_heap         swapchainDepthHeap;  
    mg_gpu_heap         vramHeap;
    mg_gpu_heap         stagingLoadHeap;
    mg_gpu_heap         vramBufferHeap;
    mg_gpu_heap         vramTextureHeap;
    mg_gpu_heap         uploadHeap;
    mg_gpu_heap         sponzaTextureHeap; 
    mg_gpu_heap         meshHeap;
    
    mg_frame_ring       frameRing;
    mg_frame_data       frames[MAX_FRAMES_IN_FLIGHT];
    uint32_t            currentFrame;
    
    mg_shader_layout    tvLayout;
    
    //mg_set_layout       sets[16];
    VkPipeline          pipelines[16]; //[]
    VkPipeline          dead_pipeline;
    VkDescriptorSet     globalSet;
    VkDescriptorSet     shadowSets[2];

    //TV Test
    VkImage             tvImage;
    VkImageView         tvImageView;
    VkSampler           tvSampler;
    
    //HOT ShadeR
    char    err[1024];
    char    liveFragSource[32768];// (le texte édité dans ImGui)
    char    liveShaderError[2048];// (le log d'erreur shaderc affiché sous l'éditeur)
    bool    pendingShaderReload;
    //3d Cube
    mg_texture depthTex;
    mg_texture defaultWhiteTex;
    mg_texture defaultNormalTex;
    mg_texture defaultOrmTex;

    mg_mesh                 cubeMesh;
    mg_material             cubeMaterial;
    
    mg_pga_camera           cam3D;
    mg_loaded_scene         sponza;
    mg_voxel_radiance       voxelRadiance;
} mg_vulkan;

typedef struct mg_swapchain_instance{
    VkDevice            device;
    VkSwapchainKHR      swapchain;
    VkExtent2D          swapchainExtent;
    VkFormat            swapchainFormat;
    uint32_t            imageCount;
    VkImage             *swapchainImages;
    VkImageView         *swapchainImageViews;
    
    VkImage             shadowImage;
    VkImageView         shadowImageView;
    VkSampler           shadowSampler;
    
    VkFormat            depthFormat;
    VkImage             depthImage;
    VkImageView         depthImageView;
    VkDeviceMemory      depthImageMemory;

    VkSemaphore*        renderFinishedSems;
} mg_swapchain;

typedef struct BufferCopyContexte{
    VkBuffer src, dst;
    VkDeviceSize size;
} BufferCopyCtx;

typedef struct ImageCopyContexte{
    VkBuffer srcBuffer;
    VkImage dstImage;
    uint32_t width, height;
} ImageCopyCtx;

mg_vulkan*      mg_get_vulkan(void);
mg_swapchain*   mg_get_swapchain(void);
VkDevice        mg_get_device(void); 


void mg_vulkan_open(void);
void mg_vulkan_close(void);

static void mg_vulkan_device_and_pool(mg_vulkan* v);

void mg_swapchain_create(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height);
void mg_swapchain_destroy(mg_swapchain* sc);

void mg_vulkan_startup(uint32_t w,uint32_t h);
void mg_vulkan_ending(void);
void mg_vulkan_next_frame(uint32_t w,uint32_t h);

void mg_create_depth_buffer(mg_vulkan* v, mg_swapchain* sc);
void mg_destroy_depth_buffer(mg_vulkan* v, mg_swapchain* sc);

void mg_immediate_submit(mg_vulkan* v, void (*record_fn)(VkCommandBuffer cmd, void* userData), void* userData);
bool mg_vram_create_buffer(mg_vulkan* v, const void* data, VkDeviceSize size,
                           VkBufferUsageFlags usage, VkBuffer* outVramBuffer);
bool mg_vram_create_texture(mg_vulkan* v, const void* rgbaPixels, uint32_t width, uint32_t height,
                            VkImage* outImage, VkImageView* outView);

void mg_frames_create(mg_vulkan* v);
void mg_frames_destroy(mg_vulkan* v);

void mg_immediate_submit(mg_vulkan* v, 
                                void (*record_fn)(VkCommandBuffer cmd, void* userData), 
                                void* userData);
void helper_record_buffer_copy(VkCommandBuffer cmd, void* userData);
bool mg_vram_create_buffer(mg_vulkan* v, const void* data, VkDeviceSize size,
                           VkBufferUsageFlags usage, VkBuffer* outVramBuffer);
void helper_record_image_copy(VkCommandBuffer cmd, void* userData);
bool mg_vram_create_texture(mg_vulkan* v, const void* rgbaPixels, uint32_t width, uint32_t height,
                            VkImage* outImage, VkImageView* outView);
#endif



