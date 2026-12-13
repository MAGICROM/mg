#ifndef MG_VOXELIZE_H
#define MG_VOXELIZE_H

#include <vulkan/vulkan.h>
#include "mg_layout.h"
#include "mg_material.h"
#include "mg_pipeline.h"

#define VOXEL_RES 128
#define VOXEL_MIP_LEVELS 8 // log2(128) + 1 = 8

typedef struct mg_voxel_radiance{
    mg_pipeline_signature   sigVoxelize;
    
    VkPipelineLayout        voxelComputePipeLayout;

    VkDescriptorSetLayout   voxelComputeSetLayout;
    VkDescriptorSetLayout   voxelGraphicSetLayout;
    VkDescriptorSetLayout   voxelizeSetLayouts[3];
        
    VkDescriptorSet         voxelizeWriteSet;
    VkDescriptorSet         voxelBounceSet[2];
    VkDescriptorSet         voxelMipSets[2][7];

    mg_texture              voxelDirectLight;
    mg_texture              voxelAlbedo; 
    mg_texture              voxelNormal;
    mg_texture              voxelRadiance[2];
} mg_voxel_radiance;

typedef struct {
    VkImage        image;
    VkDeviceMemory memory;
    VkImageView    view;                      // Vue complète (tous les mipmaps, pour sampler3D)
    VkImageView    mipViews[VOXEL_MIP_LEVELS]; // Vues individuelles (pour imageStore dans les Compute Shaders)
    uint32_t       mipLevels;
} mg_voxel_texture3d;

typedef struct {
    float model[16];   // offset 0   (64 octets) : matrice modèle de l'objet
    float color[4];    // offset 64  (16 octets) : couleur / teinte du matériau
    float voxelMin[3]; // offset 80  (12 octets) : coin min de la boîte englobante de Sponza (ex: {-20.0f, -5.0f, -20.0f})
    int32_t axis;      // offset 92  (4 octets)  : axe de projection (0 = X, 1 = Y, 2 = Z)
    float voxelMax[3]; // offset 96  (12 octets) : coin max de la boîte englobante de Sponza (ex: {20.0f, 25.0f, 20.0f})
    float _pad;        // offset 108  (4 octets)
    float _pad2[4];    // offset 112  (16 octets)
} mg_voxelize_push_constants;

void mg_create_voxel_texture3d(
    VkDevice device,
    VkPhysicalDevice physDevice,
    VkFormat format,
    uint32_t size,
    uint32_t mipLevels,
    mg_voxel_texture3d* outTex);

#endif //MG_VOXELIZE_H