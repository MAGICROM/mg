#ifndef MG_FRAME_RING_H
#define MG_FRAME_RING_H

#include "mg_gpu_heap.h"

#define MAX_FRAMES_IN_FLIGHT 2

typedef struct {
    VkBuffer buffer;              // L'unique VkBuffer partagé pour toutes les frames
    uint8_t* mappedBase;          // Pointeur CPU de base (début du buffer)
    VkDeviceSize totalSize;       // Taille totale (ex: 16 Mo)
    VkDeviceSize perFrameSize;    // Taille par frame (ex: 8 Mo)
    VkDeviceSize minUboAlignment; // Alignement matériel (ex: 64 ou 256 octets)
    
    // État dynamique par frame en vol
    VkDeviceSize currentOffset;   // Offset relatif au début de la frame active
    uint32_t frameIndex;          // 0 ou 1
} mg_frame_ring;

// Résultat d'une allocation d'uniform ou de données de frame
typedef struct {
    void* cpuPtr;                 // Pointeur prêt à être casté (ex: (CameraUBO*)alloc.cpuPtr)
    uint32_t dynamicOffset;       // Offset absolu dans le VkBuffer (à passer à vkCmdBindDescriptorSets)
} mg_frame_alloc;

// Initialise le Ring Buffer à partir de ton uploadHeap
bool mg_ring_init(mg_frame_ring* ring, VkPhysicalDevice physDev, mg_gpu_heap* uploadHeap, VkDeviceSize totalSize);

// Appeler en début de frame (juste après vkWaitForFences) pour réinitialiser le curseur de cette frame
void mg_ring_begin_frame(mg_frame_ring* ring, uint32_t frameIndex);

// Alloue une structure alignée sur minUniformBufferOffsetAlignment (pour Dynamic UBO)
mg_frame_alloc mg_ring_alloc_ubo(mg_frame_ring* ring, VkDeviceSize size);

// Alloue un bloc brut aligné sur 16 octets (pour Staging VRAM, Vertex/Index dynamiques)
mg_frame_alloc mg_ring_alloc_raw(mg_frame_ring* ring, VkDeviceSize size, VkDeviceSize alignment);

// Macro pratique pour allouer et caster directement une structure C !
#define MG_RING_PUSH_UBO(ring, Type, outOffset) \
    ((Type*)mg_ring_alloc_ubo_ptr((ring), sizeof(Type), (outOffset)))

static inline void* mg_ring_alloc_ubo_ptr(mg_frame_ring* ring, VkDeviceSize size, uint32_t* outOffset) {
    mg_frame_alloc a = mg_ring_alloc_ubo(ring, size);
    if (outOffset) *outOffset = a.dynamicOffset;
    return a.cpuPtr;
}

void mg_ring_destroy(mg_frame_ring* ring, VkDevice device);

#endif // MG_FRAME_RING_H

/*
A 
Pour un Uniform Buffer (ex: CameraUBO ou ShaderParams) :

Tu crées un seul VkDescriptorSet au démarrage de type VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC lié 
à ring.buffer (avec offset = 0 et range = sizeof(CameraUBO)). Ensuite, à chaque frame :

// 1. Allocation et cast direct en 1 ligne !
uint32_t uboOffset = 0;
CameraUBO* cam = MG_RING_PUSH_UBO(&v->frameRing, CameraUBO, &uboOffset);

// 2. Écriture directe en mémoire GPU via le pointeur casté
cam->zoom = ifc->base;
cam->mousePos[0] = ifc->wfX;
cam->mousePos[1] = ifc->wfY;

// 3. Bind avec l'offset dynamique (équivalent SetGraphicsRootConstantBufferView)
vkCmdBindDescriptorSets(
    cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout,
    0, 1, &globalDynamicDescSet,
    1, &uboOffset // <-- Ton offset dynamique calculé côté CPU !
);


B Pour blitter ta VRAM vers la texture GPU (zéro Staging Buffer séparé !) :

Tu utilises le même ring pour copier g_vram.pixels avant vkCmdCopyBufferToImage :


size_t vramBytes = VRAM_WIDTH * VRAM_HEIGHT * sizeof(uint32_t);
mg_frame_alloc upload = mg_ring_alloc_raw(&v->frameRing, vramBytes, 16);

memcpy(upload.cpuPtr, g_vram.pixels, vramBytes);

VkBufferImageCopy region = {
    .bufferOffset = upload.dynamicOffset, // <-- Offset direct dans le Ring Buffer !
    .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
    .imageExtent = { VRAM_WIDTH, VRAM_HEIGHT, 1 }
};
vkCmdCopyBufferToImage(cmd, v->frameRing.buffer, VramGPU.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
*/