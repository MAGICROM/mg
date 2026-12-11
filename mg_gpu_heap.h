#ifndef MG_GPU_HEAP_H
#define MG_GPU_HEAP_H

#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    VkDevice device;
    VkDeviceMemory memory;
    VkDeviceSize capacity;    // Taille totale allouée (ex: 64 Mo)
    VkDeviceSize offset;      // Curseur linéaire actuel
    uint8_t* mapped;          // Pointeur CPU persistant (NULL si DEVICE_LOCAL pur)
    uint32_t memoryTypeIndex;
} mg_gpu_heap;

// Macro utilitaire pour aligner n'importe quel offset sur une puissance de 2 (ex: 16, 64, 256)
#define MG_ALIGN_UP(val, align) (((val) + ((align) - 1)) & ~((align) - 1))

// --- API DE BASE DU TAS (Existante, 100% conservée) ---

bool mg_heap_init(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device,
                  VkDeviceSize size, VkMemoryPropertyFlags props);

VkDeviceSize mg_heap_alloc_raw(mg_gpu_heap* heap, VkDeviceSize size, VkDeviceSize alignment);

bool mg_heap_create_buffer(mg_gpu_heap* heap, VkDeviceSize size, VkBufferUsageFlags usage,
                           VkBuffer* outBuffer, VkDeviceSize* outOffset, void** outMappedPtr);

bool mg_heap_bind_image(mg_gpu_heap* heap, VkImage image, VkDeviceSize* outOffset);

static inline void mg_heap_reset(mg_gpu_heap* heap) { heap->offset = 0; }

void mg_heap_destroy(mg_gpu_heap* heap);

bool mg_heap_init_for_depth(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size);
bool mg_heap_init_for_textures(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size);

// --- NOUVELLES ABSTRACTIONS HAUT NIVEAU (Buffers & Textures avec état) ---

typedef struct {
    VkBuffer handle;
    VkDeviceSize size;
    VkDeviceSize heapOffset;
    void* mapped;             // Non-NULL si alloué dans un heap HOST_VISIBLE
} mg_buffer;

bool mg_buffer_create(
    mg_gpu_heap* heap,
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    mg_buffer* outBuf
);
void mg_buffer_destroy(VkDevice device, mg_buffer* buf);

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t depth;       // 0 ou 1 = 2D, > 1 = 3D (VK_IMAGE_TYPE_3D)
    uint32_t mipLevels;   // 0 ou 1 = 1 seul niveau
    
    VkFormat format;          // ex: VK_FORMAT_R8G8B8A8_UNORM ou VK_FORMAT_D32_SFLOAT
    VkImageUsageFlags usage;  // ex: SAMPLED_BIT | TRANSFER_DST_BIT ou DEPTH_STENCIL_ATTACHMENT_BIT
    VkFilter filter;          // VK_FILTER_NEAREST (pixel art) ou VK_FILTER_LINEAR (0 = NEAREST)
    VkSamplerAddressMode addressMode; // 0 = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
    bool createSampler;       // true pour texture échantillonnée, false pour depth/render target pur
} mg_texture_desc;

typedef struct {
    VkImage        image;
    VkImageView    view;
    VkImageView    mipViews[12]; // Vues individuelles par mipmap (jusqu'à 2048^3)
    VkSampler      sampler;
    VkDeviceSize   heapOffset;
    uint32_t       width;
    uint32_t       height;
    uint32_t       depth;
    uint32_t       mipLevels;
    VkFormat       format;
    VkImageLayout  currentLayout;
    VkImageAspectFlags aspectMask;
} mg_texture;

// Crée VkImage + l'alloue dans le heap + crée VkImageView (+ VkSampler optionnel)
bool mg_texture_create(mg_gpu_heap* heap, const mg_texture_desc* desc, mg_texture* outTex);
void mg_texture_destroy(VkDevice device, mg_texture* tex);

// Transitionne automatiquement la texture vers newLayout via vkCmdPipelineBarrier2
// (Si oldLayout == newLayout, ne fait rien sauf si forceBarrier == true)
void mg_texture_transition(
    VkCommandBuffer cmd,
    mg_texture* tex,
    VkImageLayout newLayout
);

// Helper pratique pour générer un mg_binding_write directement depuis une mg_texture
// (Compatible avec mg_descriptor_create / mg_descriptor_update de l'Étape 1)
#define MG_TEX_WRITE(bindingIdx, texPtr) \
    { .binding = (bindingIdx), .type = MG_SLOT_TEXTURE_2D, .imageView = (texPtr)->view, .sampler = (texPtr)->sampler }

#ifdef __cplusplus
}
#endif

#endif // MG_GPU_HEAP_H
