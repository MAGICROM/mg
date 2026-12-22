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

enum mg_created{
    MG_VALID_PIPELINE   = 0x0001, //ça veut dire que à cet index là et bien le chose
    MG_VALID_LAYOUT     = 0x0002, //il a été bel et bien été créé en bon et du forme
    MG_VALID_SETLAYOUT  = 0x0004, //on va tout stocker quelque part dans
    MG_VALID_SET        = 0x0008, //mg_pipeline.c
};

void                mg_pipe_new(VkFormat color,VkFormat depth);
void                mg_pipe_decl_vertex(VkVertexInputBindingDescription* pvert,
                                        VkVertexInputAttributeDescription* descs, 
                                        uint32_t n );
void                mg_pipe_decl_io_clr(void);
void                mg_pipe_decl_io(uint32_t set, uint32_t bind,VkDescriptorType type,VkShaderStageFlags flags);
void                mg_pipe_decl_io_array(uint32_t set, uint32_t bind, uint32_t num, VkDescriptorType type, VkShaderStageFlags flags);
void                mg_pipe_depth_test(VkBool32 test,VkBool32 write);
void                mg_pipe_blend(VkBool32 doit);
void                mg_pipe_cull(VkCullModeFlags flags);
void                mg_pipe_face(VkFrontFace face,VkBool32 shadowbias);
VkPipelineLayout    mg_layout();
VkPipelineLayout    mg_pipe_layout(uint32_t pushConstantBytes,VkShaderStageFlags pushStages);
VkPipeline          mg_pipe_create_src(const char *vertsrc,const char *fragsrc);
VkPipeline          mg_pipe_create(VkShaderModule vert,VkShaderModule frag);
VkDescriptorSet     mg_pipe_set_ubo(uint32_t set,uint32_t binding,VkDescriptorPool descriptorPool,VkBuffer buffer,VkDeviceSize size);
//Return a set layout by his number
VkDescriptorSetLayout mg_descriptor_layout(uint32_t n);
//Create a set layout by his number
VkDescriptorSetLayout mg_pipe_layout_io(uint32_t set);

void mg_pipe_destroy_io(uint32_t set);
void mg_pipe_destroy_layout(uint32_t set);
void mg_pipe_destroy(uint32_t set);
void mg_pipe_free_io(VkDescriptorPool descriptorPool,uint32_t set);



/*
mg_pipeline* pPipe =  mg_pipe_new(sc->swapchainFormat,VK_FORMAT_D32_SFLOAT);
mg_pipe_decl_vertex(vAttrs,3);

mg_pipe_decl_io_clr(void);

mg_pipe_decl_io(0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
mg_pipe_decl_io(1, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
mg_pipe_decl_io(1, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
mg_pipe_decl_io(1, 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
mg_pipe_decl_io(2, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);
mg_pipe_decl_io(2, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT);

mg_pipe_layout(pPipe,sizeof(mg_object_push_constants),VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);

VkShaderModule vertMod = mg_shader_load_and_compile("shaders/sponza.vert",shaderc_vertex_shader);
VkShaderModule fragMod = mg_shader_load_and_compile("shaders/sponza.frag",shaderc_fragment_shader);
v->pipelines[PIPELINE_FINAL] = mg_pipe_create(pPipe,vertMod,fragMod);
mg_pipe_alpha();
v->pipelines[PIPELINE_ALPHA] = mg_pipe_create(pPipe,vertMod,fragMod);
vkDestroyShaderModule(v->device, vertMod, NULL);
vkDestroyShaderModule(v->device, fragMod, NULL);
*/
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
