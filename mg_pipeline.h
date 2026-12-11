#ifndef MG_PIPELINE_H
#define MG_PIPELINE_H

#include "mg_layout.h"

#ifdef __cplusplus
extern "C" {
#endif

// Profils préconfigurés pour éviter de répéter les états Vulkan classiques
typedef enum {
    MG_PIPE_PRESET_CUSTOM = 0, // Comportement manuel (utilise les champs ci-dessous tels quels)
    MG_PIPE_PRESET_2D_SCREEN,  // Écran TV / Post-process : pas de depth, pas de culling, opaque
    MG_PIPE_PRESET_2D_SPRITE,  // Sprites / UI : pas de depth, pas de culling, alpha blending
    MG_PIPE_PRESET_3D_OPAQUE,  // Mesh 3D solide : depth test + write ON, backface culling ON
    MG_PIPE_PRESET_3D_ALPHA,   // Mesh 3D transparent : depth test ON, depth write OFF, alpha blend ON
    MG_PIPE_PRESET_WIREFRAME   // Debug 3D/2D : affichage en fil de fer (PolygonMode LINE)
} mg_pipeline_preset;

typedef struct {
    // 0. Profil de base optionnel (0 = MG_PIPE_PRESET_CUSTOM)
    mg_pipeline_preset preset;

    // 1. Interface et Shaders (renseigner signature OU layout)
    const mg_pipeline_signature* signature; // Nouvelle API multi-sets
    const mg_shader_layout* layout;         // Ancienne API (compatibilité)
    VkShaderModule vertShader;
    VkShaderModule fragShader;

    // 2. Formats des cibles de rendu (Vulkan 1.3 Dynamic Rendering)
    VkFormat colorFormat;                   // ex: sc->swapchainFormat (VK_FORMAT_UNDEFINED si depth-only)
    VkFormat depthFormat;                   // VK_FORMAT_UNDEFINED si pas de Z-buffer, ou VK_FORMAT_D32_SFLOAT

    // 3. Format des sommets (Laisser NULL / 0 si généré dans le shader via gl_VertexIndex)
    const VkVertexInputBindingDescription* vertexBindings;
    uint32_t vertexBindingCount;
    const VkVertexInputAttributeDescription* vertexAttributes;
    uint32_t vertexAttributeCount;

    // 4. Options d'état classiques (ou surcharges d'un preset)
    VkPrimitiveTopology topology;           // 0 = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST par défaut
    VkCullModeFlags cullMode;               // 0 = VK_CULL_MODE_NONE par défaut
    VkFrontFace frontFace;                  // 0 = VK_FRONT_FACE_COUNTER_CLOCKWISE par défaut
    VkCompareOp depthCompareOp;             // 0 = VK_COMPARE_OP_LESS par défaut
    bool enableBlend;
    bool enableDepthTest;
    bool disableDepthWrite;                 // Utile pour les particules / objets 3D transparents
    bool shadowlike;    
    // 5. Cache optionnel
    VkPipelineCache cache;
} mg_pipeline_desc;

// Crée un VkPipeline graphique complet en 1 appel (avec ou sans preset)
VkPipeline mg_pipeline_create(VkDevice device, const mg_pipeline_desc* desc, VkPipelineLayout rawPipelineLayout);

// Crée un VkPipeline Compute en 1 appel
VkPipeline mg_compute_pipeline_create(
    VkDevice device,
    VkPipelineLayout pipelineLayout,
    VkShaderModule compShader,
    VkPipelineCache cache
);

#ifdef __cplusplus
}
#endif

#endif // MG_PIPELINE_H
