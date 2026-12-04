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

bool mg_heap_init_for_textures(mg_gpu_heap* heap, VkPhysicalDevice physDev, VkDevice device, VkDeviceSize size) {
    memset(heap, 0, sizeof(mg_gpu_heap));
    heap->device = device;
    heap->capacity = size;

    // Image témoin RGBA8 pour récupérer le vrai memoryTypeBits matériel des textures 2D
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
        fprintf(stderr, "[GPU Heap] Echec vkAllocateMemory textures (%llu octets)\n", (unsigned long long)size);
        return false;
    }

    return true;
}