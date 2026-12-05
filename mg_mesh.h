#ifndef MG_MESH_H
#define MG_MESH_H

#include "mg_gpu_heap.h"
#include "mg_pipeline.h"

#ifdef __cplusplus
extern "C" {
#endif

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

// Crée un mesh à partir de tableaux CPU (via un tas HOST_VISIBLE pour upload direct)
bool mg_mesh_create(
    mg_gpu_heap* uploadOrVramHeap,
    const mg_vertex_3d* vertices, uint32_t vertexCount,
    const uint32_t* indices, uint32_t indexCount,
    mg_mesh* outMesh
);

// Génère un cube 3D unitaire ([-0.5 .. 0.5]) avec normales et UVs par face
bool mg_mesh_create_cube(mg_gpu_heap* heap, mg_mesh* outMesh);

// Enregistre le bind des buffers + vkCmdDrawIndexed
void mg_mesh_draw(VkCommandBuffer cmd, const mg_mesh* mesh);

void mg_mesh_destroy(VkDevice device, mg_mesh* mesh);

// 3. MATHÉMATIQUES 3D MINIMALISTES (Column-major, convention Vulkan Z=[0..1], Y inversé)
void mg_mat4_identity(float out[16]);
void mg_mat4_mul(float out[16], const float a[16], const float b[16]);
void mg_mat4_translate(float out[16], float x, float y, float z);
void mg_mat4_rotate_y(float out[16], float angleRad);
void mg_mat4_rotate_x(float out[16], float angleRad);
void mg_mat4_perspective_vk(float out[16], float fovYRad, float aspect, float nearZ, float farZ);
void mg_mat4_look_at(float out[16], const float eye[3], const float center[3], const float up[3]);

#ifdef __cplusplus
}
#endif

#endif // MG_MESH_H
