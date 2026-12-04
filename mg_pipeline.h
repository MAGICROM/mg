#ifndef MG_PIPELINE_H
#define MG_PIPELINE_H

#include "mg_layout.h"

typedef struct {
    // 1. Interface et Shaders
    const mg_shader_layout* layout;      // Généré par mg_layout_build
    VkShaderModule vertShader;
    VkShaderModule fragShader;

    // 2. Formats des cibles de rendu (Vulkan 1.3 Dynamic Rendering)
    VkFormat colorFormat;                // ex: sc->swapchainFormat
    VkFormat depthFormat;                // VK_FORMAT_UNDEFINED si pas de Z-buffer (2D), ou VK_FORMAT_D32_SFLOAT (3D)

    // 3. Format des sommets (Laisser NULL / 0 si généré dans le shader via gl_VertexIndex)
    const VkVertexInputBindingDescription* vertexBindings;
    uint32_t vertexBindingCount;
    const VkVertexInputAttributeDescription* vertexAttributes;
    uint32_t vertexAttributeCount;

    // 4. Options d'état classiques
    VkPrimitiveTopology topology;        // 0 = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST par défaut
    VkCullModeFlags cullMode;            // 0 = VK_CULL_MODE_NONE par défaut (ou VK_CULL_MODE_BACK_BIT en 3D)
    bool enableBlend;                    // Active la transparence Alpha standard
    bool enableDepthTest;                // Active le test et l'écriture Z-Buffer (si depthFormat != UNDEFINED)
} mg_pipeline_desc;

// Crée un VkPipeline complet en 1 appel
VkPipeline mg_pipeline_create(VkDevice device, const mg_pipeline_desc* desc);

#endif // MG_PIPELINE_H

/*
Grâce à tes 4 modules (mg_gpu_heap -> mg_frame_ring -> mg_layout -> mg_pipeline), 
toute la complexité de Vulkan disparaît derrière une API C aussi courte que DirectX :

mg_pipeline_desc desc = {
    .layout = &tvLayout,
    .vertShader = vertMod,
    .fragShader = fragMod,
    .colorFormat = sc->swapchainFormat,
    .enableBlend = true
};
VkPipeline tvPipeline = mg_pipeline_create(v->device, &desc);
*/