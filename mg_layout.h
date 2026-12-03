#ifndef MG_LAYOUT_H
#define MG_LAYOUT_H

#include "mg_frame_ring.h"

// Types de ressources supportées dans un Layout (façon Root Parameters DX12)
typedef enum {
    MG_SLOT_DYNAMIC_UBO, // Uniform Buffer alloué chaque frame dans mg_frame_ring
    MG_SLOT_TEXTURE_2D   // Sampler + ImageView (ex: VRAM TV, Sprites)
} mg_slot_type;

// Description déclarative d'un slot (1 ligne par binding dans le shader)
typedef struct {
    uint32_t binding;              // binding = X dans le shader GLSL
    mg_slot_type type;             // Dynamic UBO ou Texture
    VkShaderStageFlags stages;     // VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
    
    // Si MG_SLOT_DYNAMIC_UBO :
    VkDeviceSize uboStructSize;    // sizeof(MaStructureUBO)
    
    // Si MG_SLOT_TEXTURE_2D :
    VkImageView imageView;
    VkSampler sampler;
} mg_layout_slot;

// Résultat généré prêt à être utilisé par tes pipelines et tes draws
typedef struct {
    VkDescriptorSetLayout setLayout;
    VkDescriptorSet descriptorSet;
    VkPipelineLayout pipelineLayout;
    uint32_t dynamicUboCount;      // Nombre de dynamic offsets attendus lors du bind
} mg_shader_layout;

// Construit automatiquement SetLayout, DescriptorSet (peuplé) et PipelineLayout
bool mg_layout_build(
    VkDevice device,
    VkDescriptorPool pool,
    mg_frame_ring* ring,
    const mg_layout_slot* slots,
    uint32_t slotCount,
    uint32_t pushConstantBytes,
    VkShaderStageFlags pushStages,
    mg_shader_layout* outLayout
);

// Helper ultra-court pour binder le layout et ses offsets dynamiques en 1 appel
static inline void mg_layout_bind(
    VkCommandBuffer cmd,
    const mg_shader_layout* layout,
    const uint32_t* dynamicOffsets
) {
    vkCmdBindDescriptorSets(
        cmd,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        layout->pipelineLayout,
        0, 1, &layout->descriptorSet,
        layout->dynamicUboCount,
        dynamicOffsets
    );
}

void mg_layout_destroy(VkDevice device, mg_shader_layout* layout);

#endif // MG_LAYOUT_H
