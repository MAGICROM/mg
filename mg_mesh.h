#ifndef MG_MESH_H
#define MG_MESH_H

#include "mg_gpu_heap.h"
#include "mg_pipeline.h"
#include "mg_material.h"

#ifdef __cplusplus
extern "C" {
#endif

// Handle opaque (aucun #include <ktx.h> ici !)
typedef struct mg_ktx_handle_t* mg_ktx_handle;

typedef struct {
    mg_ktx_handle handle;
    VkFormat format;
    uint32_t width;
    uint32_t height;
    uint32_t mipLevels;
    size_t dataSize;
    const uint8_t* pixels;
    bool isValid;
} mg_cpu_texture;

typedef struct {
    char name[64];
    int32_t baseColorTexIndex; // -1 si absent
    int32_t normalTexIndex;    // -1 si absent
    int32_t ormTexIndex;       // -1 si absent
    float baseColorFactor[4];
    float metallicFactor;
    float roughnessFactor;
    float transmissionFactor;
    bool doubleSided;
    bool alphaMask;
} mg_cpu_material;

// 1. FORMAT DE SOMMET 3D STANDARD (32 octets alignés)
typedef struct {
    float pos[3];    // location = 0
    float normal[3]; // location = 1
    float uv[2];     // location = 2
} mg_vertex_3d;

// Renseigne automatiquement les descripteurs Vulkan pour mg_pipeline_desc
void mg_vertex_3d_get_layout(
    VkVertexInputBindingDescription* outBinding,
    VkVertexInputAttributeDescription outAttrs[3]
);

// 2. MESH 3D (Vertex + Index Buffer sur le GPU)
typedef struct {
    mg_buffer vertexBuffer;
    mg_buffer indexBuffer;
    uint32_t vertexCount;
    uint32_t indexCount;
} mg_mesh;

// Ajoute materialIndex dans ton mg_scene_part existant :
typedef struct {
    mg_mesh mesh;
    float model[16];
    float aa[3];
    float bb[3];
    bool isAlphaMasked;
    int32_t materialIndex; // <-- -1 si aucun matériau
} mg_scene_part;

typedef struct {
    mg_scene_part* parts_opaque;
    uint32_t partCount0;
    mg_scene_part* parts_transparent;
    uint32_t partCount1;
    
    mg_texture* sponzaTextures;
    uint32_t sponzaTexturesCount;
    mg_material* sponzaMaterials;
    uint32_t sponzaMaterialCount;

    mg_cpu_material* cpu_materials;
    uint32_t cpu_materialCount;

    mg_cpu_texture* cpu_textures;
    uint32_t cpu_textureCount;
    
    VkDeviceSize totalTextureBytes;
} mg_loaded_scene;

// Crée un mesh à partir de tableaux CPU (via un tas HOST_VISIBLE pour upload direct)
bool mg_mesh_create(
    mg_gpu_heap* uploadOrVramHeap,
    const mg_vertex_3d* vertices, uint32_t vertexCount,
    const uint32_t* indices, uint32_t indexCount,
    mg_mesh* outMesh
);

// Handle opaque : mg_vulkan n'a pas besoin de savoir ce qu'il y a dedans
typedef struct mg_ktx_handle_t* mg_ktx_handle;


// Fonctions implémentées dans mg_mesh.c (le seul fichier qui inclut <ktx.h>)
bool mg_scene_load(mg_gpu_heap* bufferHeap, const char* path, mg_loaded_scene* outScene);
size_t mg_ktx_get_mip_offset(mg_ktx_handle handle, uint32_t mipLevel);
void mg_scene_free_cpu_textures(mg_loaded_scene* scene);

// Génère un cube 3D unitaire ([-0.5 .. 0.5]) avec normales et UVs par face
bool mg_mesh_create_cube(mg_gpu_heap* heap, mg_mesh* outMesh);
bool mg_mesh_load_gltf(mg_gpu_heap* heap, const char* path, mg_mesh* outMesh);
bool mg_mesh_load_scene(mg_gpu_heap* heap, const char* path, mg_scene_part** outParts, uint32_t* outPartCount);

// Fonctions implémentées dans mg_mesh.c (le seul fichier qui inclut <ktx.h>)
bool mg_scene_load(mg_gpu_heap* bufferHeap, const char* path, mg_loaded_scene* outScene);
size_t mg_ktx_get_mip_offset(mg_ktx_handle handle, uint32_t mipLevel);
void mg_scene_free_cpu_textures(mg_loaded_scene* scene);
void mg_scene_free_materials_data(mg_loaded_scene* scene);

// Enregistre le bind des buffers + vkCmdDrawIndexed
void mg_mesh_draw(VkCommandBuffer cmd, const mg_mesh* mesh);

void mg_mesh_destroy(VkDevice device, mg_mesh* mesh);

// 3. MATHÉMATIQUES 3D MINIMALISTES (Column-major, convention Vulkan Z=[0..1], Y inversé)
void mg_mat4_identity(float out[16]);
void mg_mat4_mul(float out[16], const float a[16], const float b[16]);
void mg_mat4_translate(float out[16], float x, float y, float z);
void mg_mat4_rotate_y(float out[16], float angleRad);
void mg_mat4_rotate_x(float out[16], float angleRad);
void mg_mat4_perspective_vk(float out[16], float base, float fovYRad, float aspect, float nearZ, float farZ);
void mg_mat4_look_at(float out[16], const float eye[3], const float center[3], const float up[3]);
void mg_mat4_ortho_vulkan(float out[16], float left, float right, float bottom, float top, float zNear, float zFar);
bool mg_texture_create_1x1(
    mg_gpu_heap* textureHeap,
    mg_gpu_heap* uploadHeap,
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const uint8_t rgba[4],
    VkFormat format,
    mg_texture* outTex
);

bool mg_scene_upload_textures(
    mg_gpu_heap* textureHeap,     // Ton v->vramTextureHeap (DEVICE_LOCAL)
    mg_gpu_heap* uploadHeap,      // Ton v->uploadHeap (HOST_VISIBLE, 16 Mo)
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const mg_loaded_scene* scene,
    mg_texture** outTextures,      // Tableau alloué de scene->textureCount mg_texture
    uint32_t* countTextures
);

void mg_scene_free_cpu_data(mg_loaded_scene* scene);

#include <stdio.h>
static inline VkResult debug_vkAllocateMemory(VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* m, const char* file, int line) {
    VkResult r = vkAllocateMemory(d, i, a, m);
    printf("[ALLOC] %p (%llu bytes) -> %s:%d\n", (void*)(*m), (unsigned long long)i->allocationSize, file, line);
    return r;
}
#define vkAllocateMemory(d, i, a, m) debug_vkAllocateMemory(d, i, a, m, __FILE__, __LINE__)



#ifdef __cplusplus
}
#endif

#endif // MG_MESH_H
