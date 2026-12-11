// mg_vulkan.h
#include <vulkan/vulkan.h>
#include "mg_gpu_heap.h"
#include "mg_layout.h"
#include "mg_pipeline.h"
#include "mg_material.h"
#include "mg_mesh.h"
#include "mg_pga.h"


#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
    #define nullptr ((void*)0)
#endif

typedef enum {
    PIPELINE_NONE = 0,
    PIPELINE_USED,
    PIPELINE_LIST_MODIFIED
} plState;

// ============================================================================
// STRUCTURES
// ============================================================================

typedef struct {
    VkCommandBuffer commandBuffer; // Alloué depuis v->commandPool (géré par le driver)
    VkSemaphore imageAvailableSem; // Objet de synchro driver
    VkFence inFlightFence;         // Objet de synchro driver
    plState pipeline_state;
} mg_frame_data;

enum {
    PIPELINE_TV,
    PIPELINE_GRID,
    PIPELINE_ALPHA,
    PIPELINE_SHADOWMAP,
    PIPELINE_SHADOWMAP_ALPHA,
    PIPELINE_MIPMAP_VOXEL,
    PIPELINE_COMPUTE_VOXEL,
    PIPELINE_VOXELIZE,
};

typedef struct {
    VkInstance          instance;
    VkSurfaceKHR        surface;
    VkPhysicalDevice    carte_graphique;
    VkDevice            device;
    VkQueue             graphicsQueue;
    VkCommandPool       commandPool;

    uint32_t            graphicsQueueFamily; // Sauvegarde familyIndex lors de mg_init_device_and_pool
    VkDescriptorPool    imguiPool;   // Pool dédié à ImGui
    VkDescriptorPool    descriptorPool; //Pool du moteur
    mg_gpu_heap         swapchainDepthHeap;  
    mg_gpu_heap         vramHeap;
    mg_gpu_heap         stagingLoadHeap;

    mg_frame_data       frames[MAX_FRAMES_IN_FLIGHT];
    uint32_t            currentFrame;
    
    VkPipeline          pipelines[16]; //[]
    VkPipeline          dead_pipeline;
    char err[1024];
    
    //TV Test
    
    char                liveFragSource[32768];// (le texte édité dans ImGui)
    char                liveShaderError[2048];// (le log d'erreur shaderc affiché sous l'éditeur)
    bool                pendingShaderReload;
    
    VkImage             tvImage;
    VkImageView         tvImageView;
    VkSampler           tvSampler;
   
    mg_gpu_heap         vramBufferHeap;
    mg_gpu_heap         vramTextureHeap;
    mg_gpu_heap         uploadHeap;
    mg_frame_ring       frameRing;
    mg_shader_layout    tvLayout;

    //3d Cube

    mg_texture defaultWhiteTex;
    mg_texture defaultNormalTex;
    mg_texture defaultOrmTex;
    mg_texture* sponzaTextures;
    uint32_t sponzaTexturesCount;
    mg_material* sponzaMaterials;
    uint32_t sponzaMaterialCount;
    mg_gpu_heap         sponzaTextureHeap; 
  
        // Champs à garder en mémoire :
    // Champs à garder en mémoire :
    mg_gpu_heap             depthHeap;
    mg_gpu_heap             meshHeap;
    mg_texture              depthTex;
    mg_mesh                 cubeMesh;
    mg_pipeline_signature   sig3D;
    mg_pipeline_signature   sigVoxelize;
    VkPipeline              pipe3D;
    
    VkPipelineLayout        voxelGraphicPipeLayout;
    VkPipelineLayout        voxelComputePipeLayout;

    VkDescriptorSetLayout   voxelComputeSetLayout;
    VkDescriptorSetLayout   voxelGraphicSetLayout;
    VkDescriptorSetLayout   voxelizeSetLayouts[3];
        
    mg_set_layout           sets[16];
    VkDescriptorSet         globalSet3D;
    VkDescriptorSet         shadowSets[2];
    VkDescriptorSet         voxelizeWriteSet;
    VkDescriptorSet         voxelBounceSet[2];
    VkDescriptorSet         voxelMipSets[2][7];

    mg_material             cubeMaterial;
    mg_pga_camera           cam3D;

    mg_texture              voxelDirectLight;
    mg_texture              voxelAlbedo; 
    mg_texture              voxelNormal;
    mg_texture              voxelRadiance[2];
    mg_loaded_scene sponza;
    
    mg_scene_part*  sponzaParts;
    uint32_t        sponzaCount;
    uint32_t        FrameCounter;

} mg_vulkan;

typedef struct {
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

typedef struct {
    VkBuffer src, dst;
    VkDeviceSize size;
} BufferCopyCtx;

typedef struct {
    VkBuffer srcBuffer;
    VkImage dstImage;
    uint32_t width, height;
} ImageCopyCtx;

mg_vulkan* mg_get_vulkan(void);
mg_swapchain* mg_get_swapchain(void);

void mg_vulkan_open(void);
void mg_vulkan_close(void);

#ifdef _WIN32
void mg_vulkan_attach_win32(HWND hwnd);
#endif

static void mg_vulkan_device_and_pool(mg_vulkan* v);

void mg_swapchain_create(mg_vulkan* v, mg_swapchain* sc, uint32_t width, uint32_t height);
void mg_swapchain_destroy(mg_swapchain* sc);

void mg_vulkan_startup(uint32_t w,uint32_t h);
void mg_vulkan_ending(void);
void mg_vulkan_next_frame(uint32_t w,uint32_t h);

void mg_create_depth_buffer(mg_vulkan* v, mg_swapchain* sc);
void mg_destroy_depth_buffer(mg_vulkan* v, mg_swapchain* sc);

static void mg_immediate_submit(mg_vulkan* v, void (*record_fn)(VkCommandBuffer cmd, void* userData), void* userData);
bool mg_vram_create_buffer(mg_vulkan* v, const void* data, VkDeviceSize size,
                           VkBufferUsageFlags usage, VkBuffer* outVramBuffer);
bool mg_vram_create_texture(mg_vulkan* v, const void* rgbaPixels, uint32_t width, uint32_t height,
                            VkImage* outImage, VkImageView* outView);

void mg_frames_create(mg_vulkan* v);
void mg_frames_destroy(mg_vulkan* v);



