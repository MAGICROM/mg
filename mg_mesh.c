#include "mg_mesh.h"
#include <string.h>
#include <math.h>

void mg_vertex_3d_get_layout(
    VkVertexInputBindingDescription* outBinding,
    VkVertexInputAttributeDescription outAttrs[3]
) {
    outBinding->binding = 0;
    outBinding->stride = sizeof(mg_vertex_3d);
    outBinding->inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    // location 0 : pos (vec3)
    outAttrs[0] = (VkVertexInputAttributeDescription){
        .location = 0, .binding = 0,
        .format = VK_FORMAT_R32G32B32_SFLOAT,
        .offset = offsetof(mg_vertex_3d, pos)
    };
    // location 1 : normal (vec3)
    outAttrs[1] = (VkVertexInputAttributeDescription){
        .location = 1, .binding = 0,
        .format = VK_FORMAT_R32G32B32_SFLOAT,
        .offset = offsetof(mg_vertex_3d, normal)
    };
    // location 2 : uv (vec2)
    outAttrs[2] = (VkVertexInputAttributeDescription){
        .location = 2, .binding = 0,
        .format = VK_FORMAT_R32G32_SFLOAT,
        .offset = offsetof(mg_vertex_3d, uv)
    };
}

bool mg_mesh_create(
    mg_gpu_heap* heap,
    const mg_vertex_3d* vertices, uint32_t vertexCount,
    const uint32_t* indices, uint32_t indexCount,
    mg_mesh* outMesh
) {
    if (!heap || !vertices || !indices || !outMesh) return false;
    memset(outMesh, 0, sizeof(mg_mesh));

    VkDeviceSize vbSize = sizeof(mg_vertex_3d) * vertexCount;
    VkDeviceSize ibSize = sizeof(uint32_t) * indexCount;

    if (!mg_buffer_create(heap, vbSize, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &outMesh->vertexBuffer)) {
        return false;
    }
    if (!mg_buffer_create(heap, ibSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &outMesh->indexBuffer)) {
        mg_buffer_destroy(heap->device, &outMesh->vertexBuffer);
        return false;
    }

    // Copie directe si le heap est HOST_VISIBLE (ex: ton uploadHeap)
    if (outMesh->vertexBuffer.mapped && outMesh->indexBuffer.mapped) {
        memcpy(outMesh->vertexBuffer.mapped, vertices, vbSize);
        memcpy(outMesh->indexBuffer.mapped, indices, ibSize);
    }

    outMesh->vertexCount = vertexCount;
    outMesh->indexCount = indexCount;
    return true;
}

bool mg_mesh_create_cube(mg_gpu_heap* heap, mg_mesh* outMesh) {
    static const mg_vertex_3d verts[24] = {
        // Face avant (+Z)
        {{-0.5f,-0.5f, 0.5f}, { 0, 0, 1}, {0, 1}}, {{ 0.5f,-0.5f, 0.5f}, { 0, 0, 1}, {1, 1}},
        {{ 0.5f, 0.5f, 0.5f}, { 0, 0, 1}, {1, 0}}, {{-0.5f, 0.5f, 0.5f}, { 0, 0, 1}, {0, 0}},
        // Face arrière (-Z)
        {{ 0.5f,-0.5f,-0.5f}, { 0, 0,-1}, {0, 1}}, {{-0.5f,-0.5f,-0.5f}, { 0, 0,-1}, {1, 1}},
        {{-0.5f, 0.5f,-0.5f}, { 0, 0,-1}, {1, 0}}, {{ 0.5f, 0.5f,-0.5f}, { 0, 0,-1}, {0, 0}},
        // Face droite (+X)
        {{ 0.5f,-0.5f, 0.5f}, { 1, 0, 0}, {0, 1}}, {{ 0.5f,-0.5f,-0.5f}, { 1, 0, 0}, {1, 1}},
        {{ 0.5f, 0.5f,-0.5f}, { 1, 0, 0}, {1, 0}}, {{ 0.5f, 0.5f, 0.5f}, { 1, 0, 0}, {0, 0}},
        // Face gauche (-X)
        {{-0.5f,-0.5f,-0.5f}, {-1, 0, 0}, {0, 1}}, {{-0.5f,-0.5f, 0.5f}, {-1, 0, 0}, {1, 1}},
        {{-0.5f, 0.5f, 0.5f}, {-1, 0, 0}, {1, 0}}, {{-0.5f, 0.5f,-0.5f}, {-1, 0, 0}, {0, 0}},
        // Face haut (+Y)
        {{-0.5f, 0.5f, 0.5f}, { 0, 1, 0}, {0, 1}}, {{ 0.5f, 0.5f, 0.5f}, { 0, 1, 0}, {1, 1}},
        {{ 0.5f, 0.5f,-0.5f}, { 0, 1, 0}, {1, 0}}, {{-0.5f, 0.5f,-0.5f}, { 0, 1, 0}, {0, 0}},
        // Face bas (-Y)
        {{-0.5f,-0.5f,-0.5f}, { 0,-1, 0}, {0, 1}}, {{ 0.5f,-0.5f,-0.5f}, { 0,-1, 0}, {1, 1}},
        {{ 0.5f,-0.5f, 0.5f}, { 0,-1, 0}, {1, 0}}, {{-0.5f,-0.5f, 0.5f}, { 0,-1, 0}, {0, 0}},
    };

    static const uint32_t indices[36] = {
         0, 1, 2,  2, 3, 0,
         4, 5, 6,  6, 7, 4,
         8, 9,10, 10,11, 8,
        12,13,14, 14,15,12,
        16,17,18, 18,19,16,
        20,21,22, 22,23,20
    };

    return mg_mesh_create(heap, verts, 24, indices, 36, outMesh);
}

void mg_mesh_draw(VkCommandBuffer cmd, const mg_mesh* mesh) {
    if (!mesh || mesh->indexCount == 0) return;
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &mesh->vertexBuffer.handle, &offset);
    vkCmdBindIndexBuffer(cmd, mesh->indexBuffer.handle, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, mesh->indexCount, 1, 0, 0, 0);
}

void mg_mesh_destroy(VkDevice device, mg_mesh* mesh) {
    if (!mesh) return;
    mg_buffer_destroy(device, &mesh->indexBuffer);
    mg_buffer_destroy(device, &mesh->vertexBuffer);
    memset(mesh, 0, sizeof(mg_mesh));
}

// ============================================================================
// MATHÉMATIQUES 3D (Vulkan Clip Space : X[-1,1], Y[-1,1] inversé, Z[0,1])
// ============================================================================

void mg_mat4_identity(float out[16]) {
    memset(out, 0, 16 * sizeof(float));
    out[0] = out[5] = out[10] = out[15] = 1.0f;
}

void mg_mat4_mul(float out[16], const float a[16], const float b[16]) {
    float res[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            res[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    memcpy(out, res, sizeof(res));
}

void mg_mat4_translate(float out[16], float x, float y, float z) {
    mg_mat4_identity(out);
    out[12] = x; out[13] = y; out[14] = z;
}

void mg_mat4_rotate_y(float out[16], float a) {
    mg_mat4_identity(out);
    float c = cosf(a), s = sinf(a);
    out[0] = c;  out[8] = s;
    out[2] = -s; out[10] = c;
}

void mg_mat4_rotate_x(float out[16], float a) {
    mg_mat4_identity(out);
    float c = cosf(a), s = sinf(a);
    out[5] = c;  out[9] = -s;
    out[6] = s;  out[10] = c;
}

void mg_mat4_perspective_vk(float out[16], float fovYRad, float aspect, float nearZ, float farZ) {
    memset(out, 0, 16 * sizeof(float));
    float f = 1.0f / tanf(fovYRad * 0.5f);
    out[0]  = f / aspect;
    out[5]  = -f; // Inversion de l'axe Y propre à Vulkan
    out[10] = farZ / (nearZ - farZ);
    out[11] = -1.0f;
    out[14] = (nearZ * farZ) / (nearZ - farZ);
}

void mg_mat4_look_at(float out[16], const float eye[3], const float center[3], const float up[3]) {
    float fx = center[0] - eye[0], fy = center[1] - eye[1], fz = center[2] - eye[2];
    float fl = sqrtf(fx*fx + fy*fy + fz*fz);
    fx /= fl; fy /= fl; fz /= fl;

    // s = f x up
    float sx = fy * up[2] - fz * up[1];
    float sy = fz * up[0] - fx * up[2];
    float sz = fx * up[1] - fy * up[0];
    float sl = sqrtf(sx*sx + sy*sy + sz*sz);
    sx /= sl; sy /= sl; sz /= sl;

    // u = s x f
    float ux = sy * fz - sz * fy;
    float uy = sz * fx - sx * fz;
    float uz = sx * fy - sy * fx;

    mg_mat4_identity(out);
    out[0] = sx;  out[4] = sy;  out[8]  = sz;
    out[1] = ux;  out[5] = uy;  out[9]  = uz;
    out[2] = -fx; out[6] = -fy; out[10] = -fz;
    out[12] = -(sx * eye[0] + sy * eye[1] + sz * eye[2]);
    out[13] = -(ux * eye[0] + uy * eye[1] + uz * eye[2]);
    out[14] =  (fx * eye[0] + fy * eye[1] + fz * eye[2]);
}
