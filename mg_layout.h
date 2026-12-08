#ifndef MG_LAYOUT_H
#define MG_LAYOUT_H

#include "mg_frame_ring.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MG_MAX_DESCRIPTOR_SETS 4

// Types de ressources supportées dans un Set
typedef enum {
    MG_SLOT_DYNAMIC_UBO,    // Uniform Buffer alloué chaque frame dans mg_frame_ring
    MG_SLOT_TEXTURE_2D,     // Combined Image Sampler (Texture + Sampler)
    MG_SLOT_STORAGE_BUFFER  // SSBO (Compute shaders, tableaux d'instances, lumières...)
} mg_slot_type;

// 1. DESCRIPTION DU MOULE (Structure d'un Set, sans ressources liées)
typedef struct {
    uint32_t binding;
    mg_slot_type type;
    VkShaderStageFlags stages;
    uint32_t count; // 0 ou 1 par défaut (supporte les tableaux de textures si > 1)
} mg_set_binding_desc;

typedef struct {
    VkDescriptorSetLayout handle;
    uint32_t dynamicUboCount;
} mg_set_layout;

// 2. DESCRIPTION D'UNE INSTANCE (Ressources concrètes à injecter dans un DescriptorSet)
typedef struct {
    uint32_t binding;
    mg_slot_type type;

    // Pour MG_SLOT_DYNAMIC_UBO ou MG_SLOT_STORAGE_BUFFER :
    VkBuffer buffer;        // Si NULL pour DYNAMIC_UBO, utilise automatiquement ring->buffer
    VkDeviceSize offset;    // 0 par défaut
    VkDeviceSize range;     // Taille de la structure (sizeof(...)) ou VK_WHOLE_SIZE

    // Pour MG_SLOT_TEXTURE_2D :
    VkImageView imageView;
    VkSampler sampler;
} mg_binding_write;

// 3. SIGNATURE COMPLÈTE D'UN PIPELINE (Multi-sets + Push Constants)
typedef struct {
    VkPipelineLayout pipelineLayout;
    uint32_t setCount;
    mg_set_layout sets[MG_MAX_DESCRIPTOR_SETS];
} mg_pipeline_signature;

// --- API MODULAIRE (Nouvelle) ---

// Crée un moule de DescriptorSet réutilisable
bool mg_create_set_layout(
    VkDevice device,
    const mg_set_binding_desc* bindings,
    uint32_t bindingCount,
    mg_set_layout* outSetLayout
);
void mg_set_layout_destroy(VkDevice device, mg_set_layout* setLayout);

// Instancie un VkDescriptorSet à partir d'un moule et le peuple immédiatement
VkDescriptorSet mg_descriptor_create(
    VkDevice device,
    VkDescriptorPool pool,
    mg_frame_ring* ring, // Optionnel (utilisé si buffer == NULL sur un DYNAMIC_UBO)
    const mg_set_layout* setLayout,
    const mg_binding_write* writes,
    uint32_t writeCount
);

// Met à jour un VkDescriptorSet existant (ex: changer une texture à la volée)
void mg_descriptor_update(
    VkDevice device,
    mg_frame_ring* ring,
    VkDescriptorSet dstSet,
    const mg_binding_write* writes,
    uint32_t writeCount
);

// Assemble plusieurs mg_set_layout + Push Constants en un VkPipelineLayout
bool mg_create_pipelayout(
    VkDevice device,
    const mg_set_layout* setLayouts,
    uint32_t setCount,
    uint32_t pushConstantBytes,
    VkShaderStageFlags pushStages,
    mg_pipeline_signature* outSignature
);
void mg_signature_destroy(VkDevice device, mg_pipeline_signature* signature);

// Helper pour binder n'importe quel set (setIndex = 0, 1, 2...) en Graphics ou Compute
static inline void mg_descriptor_bind(
    VkCommandBuffer cmd,
    VkPipelineBindPoint bindPoint,
    VkPipelineLayout pipelineLayout,
    uint32_t setIndex,
    VkDescriptorSet set,
    uint32_t dynamicOffsetCount,
    const uint32_t* dynamicOffsets
) {
    vkCmdBindDescriptorSets(
        cmd, bindPoint, pipelineLayout,
        setIndex, 1, &set,
        dynamicOffsetCount, dynamicOffsets
    );
}

// --- API COMPATIBILITÉ (Raccourci "Tout-en-un" pour ton code existant) ---

typedef struct {
    uint32_t binding;
    mg_slot_type type;
    VkShaderStageFlags stages;
    VkDeviceSize uboStructSize;
    VkImageView imageView;
    VkSampler sampler;
} mg_layout_slot;

typedef struct {
    VkDescriptorSetLayout setLayout;
    VkDescriptorSet descriptorSet;
    VkPipelineLayout pipelineLayout;
    uint32_t dynamicUboCount;
} mg_shader_layout;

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

static inline void mg_layout_bind(
    VkCommandBuffer cmd,
    const mg_shader_layout* layout,
    const uint32_t* dynamicOffsets
) {
    mg_descriptor_bind(
        cmd,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        layout->pipelineLayout,
        0,
        layout->descriptorSet,
        layout->dynamicUboCount,
        dynamicOffsets
    );
}

void mg_layout_destroy(VkDevice device, mg_shader_layout* layout);

#ifdef __cplusplus
}
#endif

#endif // MG_LAYOUT_H
