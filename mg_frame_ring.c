#include "mg_frame_ring.h"
#include <string.h>
#include <stdio.h>

//Dans un seul heap 1 2 3 images de mémoire 
bool mg_ring_init(mg_frame_ring* ring, VkPhysicalDevice physDev, mg_gpu_heap* uploadHeap, VkDeviceSize totalSize) {
    memset(ring, 0, sizeof(mg_frame_ring));

    // 1. Récupérer l'alignement matériel exigé par le GPU pour les Dynamic Uniform Buffers
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(physDev, &props);
    ring->minUboAlignment = props.limits.minUniformBufferOffsetAlignment;
    if (ring->minUboAlignment < 16) ring->minUboAlignment = 16;

    ring->totalSize = totalSize;
    ring->perFrameSize = totalSize / MAX_FRAMES_IN_FLIGHT;

    // 2. Créer l'unique VkBuffer dans ton uploadHeap (sert à la fois d'UBO et de Transfer Src)
    VkBufferUsageFlags usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                               VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                               VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                               VK_BUFFER_USAGE_INDEX_BUFFER_BIT;

    return mg_heap_create_buffer(
        uploadHeap,
        totalSize,
        usage,
        &ring->buffer,
        NULL,
        (void**)&ring->mappedBase
    );
}

void mg_ring_begin_frame(mg_frame_ring* ring, uint32_t frameIndex) {
    ring->frameIndex = frameIndex % MAX_FRAMES_IN_FLIGHT;
    ring->currentOffset = 0; // On repart au début de la tranche de cette frame !
}

mg_frame_alloc mg_ring_alloc_raw(mg_frame_ring* ring, VkDeviceSize size, VkDeviceSize alignment) {
    mg_frame_alloc res = { NULL, 0 };
    VkDeviceSize alignedRelOffset = MG_ALIGN_UP(ring->currentOffset, alignment);

    if (alignedRelOffset + size > ring->perFrameSize) {
        fprintf(stderr, "[Frame Ring] Depassement de memoire sur la frame %u !\n", ring->frameIndex);
        return res;
    }

    // Offset absolu dans le VkBuffer global (tranche de la frame + offset courant)
    VkDeviceSize globalOffset = (ring->frameIndex * ring->perFrameSize) + alignedRelOffset;

    ring->currentOffset = alignedRelOffset + size;
    res.cpuPtr = ring->mappedBase + globalOffset;
    res.dynamicOffset = (uint32_t)globalOffset;
    return res;
}

mg_frame_alloc mg_ring_alloc_ubo(mg_frame_ring* ring, VkDeviceSize size) {
    return mg_ring_alloc_raw(ring, size, ring->minUboAlignment);
}

void mg_ring_destroy(mg_frame_ring* ring, VkDevice device) {
    if (ring->buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(device, ring->buffer, NULL);
    }
    memset(ring, 0, sizeof(mg_frame_ring));
}
