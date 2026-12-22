#ifndef MG_MATERIAL_H
#define MG_MATERIAL_H

#include "mg_pipeline.h"
#include "mg_gpu_heap.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MG_MAX_MATERIAL_PARAMS 8

typedef struct mg_PointLight {
    float position[4]; // xyz = pos, w = radius
    float color[4];    // rgb = color, w = intensity
}mg_PointLight;

// 1. CONTRAT GLOBAL DE FRAME (Set 0 - Bindé 1 fois par frame via mg_frame_ring)
typedef struct {
    float view[16];          // Matrice View (identique en 2D, caméra en 3D)
    float proj[16];          // Matrice Projection (ortho en 2D, perspective en 3D)
    float time;              // Temps écoulé (secondes)
    float deltaTime;         // Delta time de la frame
    float resolution[2];     // Résolution de la cible de rendu (largeur, hauteur)
    int lightCount;          // Nombres de lumières
    float _pad[3];           // Padding obligatoire pour aligner lights[] sur 16 octets (std140)
    mg_PointLight lights[4];    // Des lumières
    float lightSpaceMatrix[16];
} mg_global_frame_ubo;

// 2. PUSH CONSTANTS UNIVERSELLES D'UN OBJET / DRAW CALL (128 octets - garanti par Vulkan)
typedef struct {
    float model[16];                        // Matrice Transform (ou pos/scale en 2D) -> 64 octets
    float color[4];                         // Teinte / Modulation RGBA -> 16 octets
    float params[MG_MAX_MATERIAL_PARAMS];   // 8 variables libres du matériau -> 32 octets
    float extra[4];                         // Réservé (UV rect, index, etc.) -> 16 octets
} mg_object_push_constants;

// 3. MATÉRIAU MODULAIRE (Combine Pipeline + Ressources Set 1 + Paramètres)
typedef struct {
    char name[64];
    VkPipeline pipeline;                    // Pipeline graphique associé
    VkPipelineLayout pipelineLayout;        // Signature associée
    VkDescriptorSet materialSet;            // Set 1 (Textures / UBO spécifiques au matériau)
    float params[MG_MAX_MATERIAL_PARAMS];   // Paramètres réglables (exposables dans ImGui)
} mg_material;

// 4. CONTEXTE DE RENDU DE LA FRAME (Évite les binds redondants de pipeline/set)
typedef struct {
    VkCommandBuffer cmd;
    VkPipeline boundPipeline;
    VkDescriptorSet boundMaterialSet;
    VkDescriptorSet globalSet;              // Set 0
    uint32_t globalDynamicOffset;
} mg_render_pass_ctx;

// Initialise un matériau à partir d'un pipeline et de ses ressources (Set 1)
bool mg_material_create(
    VkDevice device,
    VkDescriptorPool pool,
    const char* name,
    VkPipeline pipeline,
    const VkPipelineLayout pipelinelayout,
    const VkDescriptorSetLayout* p_descriptorlayout,
    const mg_binding_write* resources,
    uint32_t resourceCount,
    mg_material* outMat
);

// Remplace à la volée les textures d'un matériau existant (sans toucher au pipeline)
void mg_material_set_resources(
    VkDevice device,
    mg_material* mat,
    const mg_binding_write* resources,
    uint32_t resourceCount
);

// Démarre une passe de dessin et bind le Set 0 global
void mg_render_begin_pass(
    mg_render_pass_ctx* ctx,
    VkCommandBuffer cmd,
    VkPipelineLayout globalLayout,
    VkDescriptorSet globalSet,
    uint32_t globalDynamicOffset
);

// Bind le pipeline (uniquement si différent), le Set 1 du matériau, et envoie les Push Constants
void mg_render_bind_material(
    mg_render_pass_ctx* ctx,
    const mg_material* mat,
    const mg_object_push_constants* objData
);

#ifdef __cplusplus
}
#endif

#endif // MG_MATERIAL_H
