#include "mg_voxel3d.h"
#include <string.h>

void mg_create_voxel_texture3d(
    VkDevice device,
    VkPhysicalDevice physDevice,
    VkFormat format,
    uint32_t size,
    uint32_t mipLevels,
    mg_voxel_texture3d* outTex)
{
    memset(outTex, 0, sizeof(*outTex));
    outTex->mipLevels = mipLevels;

    // 1. Création de la VkImage 3D
    VkImageCreateInfo imgInfo = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_3D,
        .format        = format,
        .extent        = { size, size, size },
        .mipLevels     = mipLevels,
        .arrayLayers   = 1, // Obligatoirement 1 pour VK_IMAGE_TYPE_3D
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        // STORAGE_BIT : écriture via imageStore (voxélisation + compute mipmaps/rebonds)
        // SAMPLED_BIT : lecture trilinéaire matérielle via sampler3D (cone tracing)
        // TRANSFER_DST_BIT : pour vkCmdClearColorImage au début de chaque frame
        .usage         = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    vkCreateImage(device, &imgInfo, NULL, &outTex->image);

    // 2. Allocation mémoire GPU (DEVICE_LOCAL)
    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(device, outTex->image, &memReq);

    VkPhysicalDeviceMemoryProperties memProps;
    vkGetPhysicalDeviceMemoryProperties(physDevice, &memProps);
    uint32_t memTypeIndex = UINT32_MAX;
    for (uint32_t i = 0; i < memProps.memoryTypeCount; i++) {
        if ((memReq.memoryTypeBits & (1 << i)) &&
            (memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
            memTypeIndex = i;
            break;
        }
    }

    VkMemoryAllocateInfo allocInfo = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = memReq.size,
        .memoryTypeIndex = memTypeIndex
    };
    vkAllocateMemory(device, &allocInfo, NULL, &outTex->memory);
    vkBindImageMemory(device, outTex->image, outTex->memory, 0);

    // 3. Vue principale (englobe tous les mipmaps pour le sampler3D)
    VkImageViewCreateInfo viewInfo = {
        .sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image    = outTex->image,
        .viewType = VK_IMAGE_VIEW_TYPE_3D,
        .format   = format,
        .subresourceRange = {
            .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel   = 0,
            .levelCount     = mipLevels,
            .baseArrayLayer = 0,
            .layerCount     = 1
        }
    };
    vkCreateImageView(device, &viewInfo, NULL, &outTex->view);

    // 4. Vues par niveau de mipmap (pour écrire chaque mip en Compute Shader)
    for (uint32_t mip = 0; mip < mipLevels; mip++) {
        viewInfo.subresourceRange.baseMipLevel = mip;
        viewInfo.subresourceRange.levelCount   = 1;
        vkCreateImageView(device, &viewInfo, NULL, &outTex->mipViews[mip]);
    }
}