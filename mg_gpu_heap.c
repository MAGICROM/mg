#include "mg_vulkan.h"
#include "mg_gpu_heap.h"
#include <string.h>
#include <stdio.h>

static uint32_t find_mem_type(VkPhysicalDevice physDev, uint32_t typeFilter, VkMemoryPropertyFlags props) {
    VkPhysicalDeviceMemoryProperties memProps;
    vkGetPhysicalDeviceMemoryProperties(physDev, &memProps);
    for (uint32_t i = 0; i < memProps.memoryTypeCount; i++) {
        // Si typeFilter == 0 (allocation générique), on cherche juste les flags correspondants
        bool typeOk = (typeFilter == 0) || ((typeFilter & (1 << i)) != 0);
        if (typeOk && (memProps.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    return UINT32_MAX;
}

bool mg_heap_init_for_depth(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size) {
    memset(heap, 0, sizeof(mg_gpu_heap));
    heap->device = device;
    heap->capacity = size;

    // Image témoin de profondeur pour obtenir le vrai memoryTypeBits matériel
    VkImage dummyImg;
    VkImageCreateInfo imgInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT,
        .extent = { 64, 64, 1 },
        .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
    };
    vkCreateImage(device, &imgInfo, NULL, &dummyImg);
    VkMemoryRequirements reqs;
    vkGetImageMemoryRequirements(device, dummyImg, &reqs);
    vkDestroyImage(device, dummyImg, NULL);

    heap->memoryTypeIndex = find_mem_type(physDev, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (heap->memoryTypeIndex == UINT32_MAX) return false;

    VkMemoryAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = size,
        .memoryTypeIndex = heap->memoryTypeIndex
    };
    return vkAllocateMemory(device, &allocInfo, NULL, &heap->memory) == VK_SUCCESS;
}

bool mg_heap_init(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device,
                  VkDeviceSize size, VkMemoryPropertyFlags props) {
    memset(heap, 0, sizeof(mg_gpu_heap));
    heap->device = device;
    heap->capacity = size;

    // On crée un buffer témoin de 1 octet pour connaître les bits de mémoire compatibles sur ce GPU
    VkBuffer dummyBuf;
    VkBufferCreateInfo dummyInfo = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = 64,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
    };
    vkCreateBuffer(device, &dummyInfo, NULL, &dummyBuf);
    VkMemoryRequirements reqs;
    vkGetBufferMemoryRequirements(device, dummyBuf, &reqs);
    vkDestroyBuffer(device, dummyBuf, NULL);

    heap->memoryTypeIndex = find_mem_type(physDev, reqs.memoryTypeBits, props);
    if (heap->memoryTypeIndex == UINT32_MAX) {
        fprintf(stderr, "[GPU Heap] Type de memoire introuvable\n");
        return false;
    }

    VkMemoryAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = size,
        .memoryTypeIndex = heap->memoryTypeIndex
    };

    if (vkAllocateMemory(device, &allocInfo, NULL, &heap->memory) != VK_SUCCESS) {
        fprintf(stderr, "[GPU Heap] Echec vkAllocateMemory (%llu octets)\n", (unsigned long long)size);
        return false;
    }

    // Si la mémoire est visible par le CPU, on la mappe une bonne fois pour toutes !
    if (props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
        vkMapMemory(device, heap->memory, 0, size, 0, (void**)&heap->mapped);
    }

    return true;
}

VkDeviceSize mg_heap_alloc_raw(mg_gpu_heap* heap, VkDeviceSize size, VkDeviceSize alignment) {
    VkDeviceSize alignedOffset = MG_ALIGN_UP(heap->offset, alignment);
    if (alignedOffset + size > heap->capacity) {
        fprintf(stderr, "[GPU Heap] Depassement de capacite ! (%llu / %llu)\n",
                (unsigned long long)(alignedOffset + size), (unsigned long long)heap->capacity);
        return UINT64_MAX;
    }
    heap->offset = alignedOffset + size;
    return alignedOffset;
}

bool mg_heap_create_buffer(mg_gpu_heap* heap, VkDeviceSize size, VkBufferUsageFlags usage,
                           VkBuffer* outBuffer, VkDeviceSize* outOffset, void** outMappedPtr) {
    VkBufferCreateInfo bufInfo = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE
    };

    if (vkCreateBuffer(heap->device, &bufInfo, NULL, outBuffer) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements reqs;
    vkGetBufferMemoryRequirements(heap->device, *outBuffer, &reqs);

    VkDeviceSize offset = mg_heap_alloc_raw(heap, reqs.size, reqs.alignment);
    if (offset == UINT64_MAX) {
        vkDestroyBuffer(heap->device, *outBuffer, NULL);
        return false;
    }

    vkBindBufferMemory(heap->device, *outBuffer, heap->memory, offset);

    if (outOffset) *outOffset = offset;
    if (outMappedPtr) {
        *outMappedPtr = heap->mapped ? (heap->mapped + offset) : NULL;
    }
    return true;
}

bool mg_heap_bind_image(mg_gpu_heap* heap, VkImage image, VkDeviceSize* outOffset) {
    VkMemoryRequirements reqs;
    vkGetImageMemoryRequirements(heap->device, image, &reqs);

    VkDeviceSize offset = mg_heap_alloc_raw(heap, reqs.size, reqs.alignment);
    if (offset == UINT64_MAX) return false;

    vkBindImageMemory(heap->device, image, heap->memory, offset);
    if (outOffset) *outOffset = offset;
    return true;
}

// ============================================================================
// IMPLÉMENTATION DES BUFFERS & TEXTURES AVEC SUIVI DE BARRIÈRES
// ============================================================================

bool mg_buffer_create(
    mg_gpu_heap* heap,
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    mg_buffer* outBuf
) {
    if (!heap || !outBuf || size == 0) return false;
    outBuf->handle = VK_NULL_HANDLE;
    outBuf->size = size;
    outBuf->heapOffset = 0;
    outBuf->mapped = NULL;

    return mg_heap_create_buffer(
        heap, size, usage,
        &outBuf->handle, &outBuf->heapOffset, &outBuf->mapped
    );
}

void mg_heap_destroy(mg_gpu_heap* heap) {
    if (!heap || heap->device == VK_NULL_HANDLE) return;
    if (heap->mapped) {
        vkUnmapMemory(heap->device, heap->memory);
    }
    if (heap->memory != VK_NULL_HANDLE) {
        vkFreeMemory(heap->device, heap->memory, NULL);
    }
    memset(heap, 0, sizeof(mg_gpu_heap));
}

void mg_buffer_destroy(VkDevice device, mg_buffer* buf) {
    if (!buf) return;
    if (buf->handle != VK_NULL_HANDLE) {
        vkDestroyBuffer(device, buf->handle, NULL);
        buf->handle = VK_NULL_HANDLE;
    }
    buf->mapped = NULL;
    buf->size = 0;
    buf->heapOffset = 0;
}

static bool mg_is_depth_format(VkFormat format) {
    return (format == VK_FORMAT_D32_SFLOAT ||
            format == VK_FORMAT_D32_SFLOAT_S8_UINT ||
            format == VK_FORMAT_D24_UNORM_S8_UINT ||
            format == VK_FORMAT_D16_UNORM ||
            format == VK_FORMAT_D16_UNORM_S8_UINT);
}

bool mg_texture_create(mg_gpu_heap* heap, const mg_texture_desc* desc, mg_texture* outTex) {
    if (!heap || !desc || !outTex || desc->width == 0 || desc->height == 0) return false;

    uint32_t depth     = (desc->depth > 0) ? desc->depth : 1;
    uint32_t mipLevels = (desc->mipLevels > 0) ? desc->mipLevels : 1;
    bool     is3D      = (depth > 1);

    memset(outTex, 0, sizeof(*outTex));
    outTex->width         = desc->width;
    outTex->height        = desc->height;
    outTex->depth         = depth;
    outTex->mipLevels     = mipLevels;
    outTex->format        = desc->format;
    outTex->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    outTex->aspectMask    = mg_is_depth_format(desc->format)
        ? VK_IMAGE_ASPECT_DEPTH_BIT
        : VK_IMAGE_ASPECT_COLOR_BIT;

    VkImageCreateInfo imgInfo = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = is3D ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D,
        .format        = desc->format,
        .extent        = { desc->width, desc->height, depth },
        .mipLevels     = mipLevels,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = desc->usage,
        .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };

    if (vkCreateImage(heap->device, &imgInfo, NULL, &outTex->image) != VK_SUCCESS) {
        return false;
    }

    if (!mg_heap_bind_image(heap, outTex->image, &outTex->heapOffset)) {
        mg_texture_destroy(heap->device, outTex);
        return false;
    }

    VkImageViewCreateInfo viewInfo = {
        .sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image    = outTex->image,
        .viewType = is3D ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D,
        .format   = desc->format,
        .subresourceRange = {
            .aspectMask     = outTex->aspectMask,
            .baseMipLevel   = 0,
            .levelCount     = mipLevels,
            .baseArrayLayer = 0,
            .layerCount     = 1
        }
    };

    if (vkCreateImageView(heap->device, &viewInfo, NULL, &outTex->view) != VK_SUCCESS) {
        mg_texture_destroy(heap->device, outTex);
        return false;
    }

    // Créer les vues individuelles par niveau de mipmap si mipLevels > 1 (pour imageStore en Compute)
    if (mipLevels > 1 && mipLevels <= 12) {
        for (uint32_t m = 0; m < mipLevels; m++) {
            viewInfo.subresourceRange.baseMipLevel = m;
            viewInfo.subresourceRange.levelCount   = 1;
            vkCreateImageView(heap->device, &viewInfo, NULL, &outTex->mipViews[m]);
        }
    }

    if (desc->createSampler) {
        VkFilter filter = desc->filter ? desc->filter : VK_FILTER_NEAREST;
        VkSamplerAddressMode addr = desc->addressMode ? desc->addressMode : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

        VkSamplerCreateInfo sampInfo = {
            .sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter    = filter,
            .minFilter    = filter,
            // Indispensable pour le Cone Tracing : interpolation linéaire entre les mipmaps 3D !
            .mipmapMode   = (mipLevels > 1) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = addr,
            .addressModeV = addr,
            .addressModeW = addr,
            .minLod       = 0.0f,
            .maxLod       = (float)mipLevels,
            .maxAnisotropy = 1.0f,
            .borderColor  = VK_BORDER_COLOR_INT_OPAQUE_BLACK
        };

        if (vkCreateSampler(heap->device, &sampInfo, NULL, &outTex->sampler) != VK_SUCCESS) {
            mg_texture_destroy(heap->device, outTex);
            return false;
        }
    }

    return true;
}


void mg_texture_destroy(VkDevice device, mg_texture* tex) {
    if (!tex) return;
    if (tex->sampler != VK_NULL_HANDLE) {
        vkDestroySampler(device, tex->sampler, NULL);
        tex->sampler = VK_NULL_HANDLE;
    }
    for (uint32_t m = 0; m < 12; m++) {
        if (tex->mipViews[m] != VK_NULL_HANDLE) {
            vkDestroyImageView(device, tex->mipViews[m], NULL);
            tex->mipViews[m] = VK_NULL_HANDLE;
        }
    }
    if (tex->view != VK_NULL_HANDLE) {
        vkDestroyImageView(device, tex->view, NULL);
        tex->view = VK_NULL_HANDLE;
    }
    if (tex->image != VK_NULL_HANDLE) {
        vkDestroyImage(device, tex->image, NULL);
        tex->image = VK_NULL_HANDLE;
    }
    tex->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;
}

static void mg_layout_to_stage_access(
    VkImageLayout layout,
    bool isSrc,
    VkPipelineStageFlags2* outStage,
    VkAccessFlags2* outAccess
) {
    switch (layout) {
        case VK_IMAGE_LAYOUT_UNDEFINED:
            *outStage = isSrc ? VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            *outAccess = 0;
            break;

        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            *outStage = VK_PIPELINE_STAGE_2_COPY_BIT;
            *outAccess = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            break;

        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            *outStage = VK_PIPELINE_STAGE_2_COPY_BIT;
            *outAccess = VK_ACCESS_2_TRANSFER_READ_BIT;
            break;

        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            *outStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            *outAccess = VK_ACCESS_2_SHADER_READ_BIT;
            break;

        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            *outStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            *outAccess = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
            break;

        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            *outStage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
            *outAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            break;

        case VK_IMAGE_LAYOUT_GENERAL:
            *outStage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            *outAccess = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            break;

        default:
            *outStage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            *outAccess = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            break;
    }
}

void mg_texture_transition(
    VkCommandBuffer cmd,
    mg_texture* tex,
    VkImageLayout newLayout
) {
    if (!tex || tex->image == VK_NULL_HANDLE || tex->currentLayout == newLayout) {
        return;
    }

    VkPipelineStageFlags2 srcStage = 0, dstStage = 0;
    VkAccessFlags2 srcAccess = 0, dstAccess = 0;
    mg_layout_to_stage_access(tex->currentLayout, true, &srcStage, &srcAccess);
    mg_layout_to_stage_access(newLayout, false, &dstStage, &dstAccess);

    VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = srcStage,
        .srcAccessMask = srcAccess,
        .dstStageMask = dstStage,
        .dstAccessMask = dstAccess,
        .oldLayout = tex->currentLayout,
        .newLayout = newLayout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = tex->image,
        .subresourceRange = {
            .aspectMask = tex->aspectMask,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1
        }
    };

    VkDependencyInfo dep = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier
    };

    vkCmdPipelineBarrier2(cmd, &dep);
    tex->currentLayout = newLayout;
}

bool mg_heap_init_for_textures(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size) {
    memset(heap, 0, sizeof(mg_gpu_heap));
    heap->device = device;
    heap->capacity = size;

    // Image témoin RGBA8 pour récupérer le vrai memoryTypeBits matériel des cpu_textures 2D
    VkImage dummyImg;
    VkImageCreateInfo imgInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { 64, 64, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
    };

    if (vkCreateImage(device, &imgInfo, NULL, &dummyImg) != VK_SUCCESS) {
        return false;
    }

    VkMemoryRequirements reqs;
    vkGetImageMemoryRequirements(device, dummyImg, &reqs);
    vkDestroyImage(device, dummyImg, NULL);

    heap->memoryTypeIndex = find_mem_type(physDev, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (heap->memoryTypeIndex == UINT32_MAX) {
        fprintf(stderr, "[GPU Heap] Type de memoire texture introuvable\n");
        return false;
    }

    VkMemoryAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = size,
        .memoryTypeIndex = heap->memoryTypeIndex
    };

    if (vkAllocateMemory(device, &allocInfo, NULL, &heap->memory) != VK_SUCCESS) {
        fprintf(stderr, "[GPU Heap] Echec vkAllocateMemory cpu_textures (%llu octets)\n", (unsigned long long)size);
        return false;
    }

    return true;
}

void mg_immediate_submit(mg_vulkan* v, void (*record_fn)(VkCommandBuffer cmd, void* userData), void* userData) {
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

void helper_record_buffer_copy(VkCommandBuffer cmd, void* userData) {
    BufferCopyCtx* ctx = (BufferCopyCtx*)userData;
    VkBufferCopy region = { .srcOffset = 0, .dstOffset = 0, .size = ctx->size };
    vkCmdCopyBuffer(cmd, ctx->src, ctx->dst, 1, &region);
}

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

void helper_record_image_copy(VkCommandBuffer cmd, void* userData) {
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

