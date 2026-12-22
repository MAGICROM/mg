#include "mg_mesh.h"
#include <string.h>
#include <math.h>
#include <ktx.h>
#include <ktxvulkan.h>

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

void mg_mat4_perspective_vk(float out[16], float base, float fovYRad, float aspect, float nearZ, float farZ) {
    memset(out, 0, 16 * sizeof(float));
    float f = base / tanf(fovYRad * 0.5f);
    out[0]  = f / aspect;
    out[5]  = -f; // Inversion de l'axe Y propre à Vulkan
    out[10] = farZ / (nearZ - farZ);
    out[11] = -1.0f;
    out[14] = (nearZ * farZ) / (nearZ - farZ);
}

void mg_mat4_ortho_vulkan(float out[16], float left, float right, float bottom, float top, float zNear, float zFar) {
    memset(out, 0, sizeof(float) * 16);
    out[0]  =  2.0f / (right - left);
    out[5]  = -2.0f / (top - bottom); // Y inversé pour Vulkan NDC
    out[10] =  1.0f / (zNear - zFar); // Z mappé sur [0, 1] (main droite, regard vers -Z)
    out[12] = -(right + left) / (right - left);
    out[13] =  (top + bottom) / (top - bottom);
    out[14] =  zNear / (zNear - zFar);
    out[15] =  1.0f;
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

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define CGLTF_IMPLEMENTATION
#include "deps/cgltf/cgltf.h"

bool mg_mesh_load_gltf(mg_gpu_heap* heap, const char* path, mg_mesh* outMesh) {
    cgltf_options options = {0};
    cgltf_data* data = NULL;

    if (cgltf_parse_file(&options, path, &data) != cgltf_result_success) return false;
    if (cgltf_load_buffers(&options, data, path) != cgltf_result_success) {
        cgltf_free(data);
        return false;
    }

    if (data->meshes_count == 0 || data->meshes[0].primitives_count == 0) {
        cgltf_free(data);
        return false;
    }

    cgltf_primitive* prim = &data->meshes[0].primitives[0];
    cgltf_accessor *posAcc = NULL, *normAcc = NULL, *uvAcc = NULL;

    for (cgltf_size i = 0; i < prim->attributes_count; i++) {
        cgltf_attribute* attr = &prim->attributes[i];
        if (attr->type == cgltf_attribute_type_position) posAcc = attr->data;
        if (attr->type == cgltf_attribute_type_normal)   normAcc = attr->data;
        if (attr->type == cgltf_attribute_type_texcoord && attr->index == 0) uvAcc = attr->data;
    }

    if (!posAcc || !prim->indices) {
        cgltf_free(data);
        return false;
    }

    uint32_t vertexCount = (uint32_t)posAcc->count;
    uint32_t indexCount  = (uint32_t)prim->indices->count;

    mg_vertex_3d* verts = malloc(sizeof(mg_vertex_3d) * vertexCount);
    uint32_t* indices   = malloc(sizeof(uint32_t) * indexCount);

    for (uint32_t i = 0; i < vertexCount; i++) {
        cgltf_accessor_read_float(posAcc, i, verts[i].pos, 3);
        if (normAcc) cgltf_accessor_read_float(normAcc, i, verts[i].normal, 3);
        else         { verts[i].normal[0] = 0.0f; verts[i].normal[1] = 1.0f; verts[i].normal[2] = 0.0f; }

        if (uvAcc)   cgltf_accessor_read_float(uvAcc, i, verts[i].uv, 2);
        else         { verts[i].uv[0] = 0.0f; verts[i].uv[1] = 0.0f; }
    }

    for (uint32_t i = 0; i < indexCount; i++) {
        indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
    }

    bool ok = mg_mesh_create(heap, verts, vertexCount, indices, indexCount, outMesh);

    free(verts);
    free(indices);
    cgltf_free(data);
    return ok;
}

#include <ktx.h>
#include <ktxvulkan.h>

/*bool mg_scene_upload_cpu_textures(
    mg_gpu_heap* textureHeap,     // Ton v->vramTextureHeap (DEVICE_LOCAL)
    mg_gpu_heap* uploadHeap,      // Ton v->uploadHeap (HOST_VISIBLE, 16 Mo)
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const mg_loaded_scene* scene,
    mg_texture** outTextures      // Tableau alloué de scene->cpu_textureCount mg_texture
) {
    if (!textureHeap || !uploadHeap || !scene || !outTextures) return false;
    *outTextures = NULL;

    if (scene->cpu_textureCount == 0) return true;

    mg_texture* gpuTextures = calloc(scene->cpu_textureCount, sizeof(mg_texture));
    if (!gpuTextures) return false;

    VkDevice device = textureHeap->device;

    // 1. Créer un buffer temporaire couvrant tout uploadHeap pour les copies
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkBufferCreateInfo bufInfo = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size  = uploadHeap->capacity,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT
    };
    vkCreateBuffer(device, &bufInfo, NULL, &stagingBuffer);
    vkBindBufferMemory(device, stagingBuffer, uploadHeap->memory, 0);

    // 2. Allouer un CommandBuffer réutilisable pour nos batches
    VkCommandBufferAllocateInfo cmdAlloc = {
        .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool        = cmdPool,
        .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1
    };
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(device, &cmdAlloc, &cmd);

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };

    VkDeviceSize stagingCursor = 0;
    bool isRecording = false;

    for (uint32_t i = 0; i < scene->cpu_textureCount; i++) {
        const mg_cpu_texture* src = &scene->cpu_textures[i];
        if (!src->isValid || !src->pixels || src->dataSize == 0) continue;

        // Alignement strict requis par Vulkan pour vkCmdCopyBufferToImage (multiple de 4 ou texel block)
        VkDeviceSize alignedStgOffset = (stagingCursor + 15) & ~((VkDeviceSize)15);

        // Si le batch actuel est plein, on le soumet au GPU et on repart à 0 dans uploadHeap
        if (alignedStgOffset + src->dataSize > uploadHeap->capacity) {
            if (isRecording) {
                vkEndCommandBuffer(cmd);
                VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
                vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
                vkQueueWaitIdle(transferQueue);
                vkResetCommandBuffer(cmd, 0);
                isRecording = false;
            }
            stagingCursor = 0;
            alignedStgOffset = 0;

            if (src->dataSize > uploadHeap->capacity) {
                // Sécurité : une seule texture dépasse 16 Mo
                continue;
            }
        }

        if (!isRecording) {
            vkBeginCommandBuffer(cmd, &beginInfo);
            isRecording = true;
        }

        // 3. Créer la VkImage finale et la sub-allouer dans vramTextureHeap
        mg_texture* dst = &gpuTextures[i];
        dst->width         = src->width;
        dst->height        = src->height;
        dst->format        = src->format;
        dst->aspectMask    = VK_IMAGE_ASPECT_COLOR_BIT;
        dst->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        VkImageCreateInfo imgInfo = {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType     = VK_IMAGE_TYPE_2D,
            .format        = src->format,
            .extent        = { src->width, src->height, 1 },
            .mipLevels     = src->mipLevels,
            .arrayLayers   = 1,
            .samples       = VK_SAMPLE_COUNT_1_BIT,
            .tiling        = VK_IMAGE_TILING_OPTIMAL,
            .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
        };
        vkCreateImage(device, &imgInfo, NULL, &dst->image);

        VkMemoryRequirements memReqs;
        vkGetImageMemoryRequirements(device, dst->image, &memReqs);
        VkDeviceSize alignedVramOffset = (textureHeap->offset + memReqs.alignment - 1) & ~(memReqs.alignment - 1);

        if (alignedVramOffset + memReqs.size > textureHeap->capacity) {
            vkDestroyImage(device, dst->image, NULL);
            dst->image = VK_NULL_HANDLE;
            break; // vramTextureHeap plein
        }

        vkBindImageMemory(device, dst->image, textureHeap->memory, alignedVramOffset);
        dst->heapOffset = alignedVramOffset;
        textureHeap->offset = alignedVramOffset + memReqs.size;

        // 4. Copier les pixels CPU (tous mipmaps) dans uploadHeap
        memcpy(uploadHeap->mapped + alignedStgOffset, src->pixels, src->dataSize);
        stagingCursor = alignedStgOffset + src->dataSize;

        // 5. Enregistrer les barrières et la copie des mipmaps dans le CommandBuffer
        VkImageMemoryBarrier2 barrierToDst = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask     = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            .srcAccessMask    = 0,
            .dstStageMask     = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            .dstAccessMask    = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .oldLayout        = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout        = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .image            = dst->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        VkDependencyInfo dep1 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrierToDst };
        vkCmdPipelineBarrier2(cmd, &dep1);

        VkBufferImageCopy* regions = malloc(sizeof(VkBufferImageCopy) * src->mipLevels);
        for (uint32_t mip = 0; mip < src->mipLevels; mip++) {
            size_t mipOffset = mg_ktx_get_mip_offset(src->handle, mip);
            regions[mip] = (VkBufferImageCopy){
                .bufferOffset     = alignedStgOffset + mipOffset,
                .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1 },
                .imageExtent      = {
                    (src->width >> mip) > 1 ? (src->width >> mip) : 1,
                    (src->height >> mip) > 1 ? (src->height >> mip) : 1,
                    1
                }
            };
        }
        vkCmdCopyBufferToImage(cmd, stagingBuffer, dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, src->mipLevels, regions);
        free(regions);

        VkImageMemoryBarrier2 barrierToShader = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask     = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            .srcAccessMask    = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask     = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .dstAccessMask    = VK_ACCESS_2_SHADER_READ_BIT,
            .oldLayout        = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout        = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .image            = dst->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        VkDependencyInfo dep2 = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrierToShader };
        vkCmdPipelineBarrier2(cmd, &dep2);

        // 6. Créer la VkImageView et le VkSampler
        VkImageViewCreateInfo viewInfo = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image            = dst->image,
            .viewType         = VK_IMAGE_VIEW_TYPE_2D,
            .format           = dst->format,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        vkCreateImageView(device, &viewInfo, NULL, &dst->view);

        VkSamplerCreateInfo samplerInfo = {
            .sType            = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter        = VK_FILTER_LINEAR,
            .minFilter        = VK_FILTER_LINEAR,
            .mipmapMode       = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeV     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeW     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .maxLod           = (float)src->mipLevels,
            .anisotropyEnable = VK_TRUE,
            .maxAnisotropy    = 16.0f
        };
        vkCreateSampler(device, &samplerInfo, NULL, &dst->sampler);
    }

    // 7. Soumettre le dernier batch en cours
    if (isRecording) {
        vkEndCommandBuffer(cmd);
        VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
        vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
        vkQueueWaitIdle(transferQueue);
    }

    // 8. Nettoyage des ressources temporaires de staging
    vkFreeCommandBuffers(device, cmdPool, 1, &cmd);
    vkDestroyBuffer(device, stagingBuffer, NULL);
    uploadHeap->offset = 0; // On rend tout uploadHeap disponible pour la suite !

    *outTextures = gpuTextures;
    return true;
}// Note : Passe lui ton stagingHeap (ou buffer/queue/cmdPool selon comment ton moteur exécute les copies)
*/

bool mg_scene_upload_textures(
    mg_gpu_heap* textureHeap,     // v->vramTextureHeap (DEVICE_LOCAL, ~259 Mo+)
    mg_gpu_heap* uploadHeap,      // v->uploadHeap (HOST_VISIBLE, taille = maxSingleTextureSize)
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const mg_loaded_scene* scene,
    mg_texture** outTextures,      // Tableau alloué de scene->cpu_textureCount mg_texture
    uint32_t* countTextures
) {
    if (!textureHeap || !uploadHeap || !scene || !outTextures) return false;
    *outTextures = NULL;

    if (scene->cpu_textureCount == 0) return true;

    mg_texture* gpuTextures = calloc(scene->cpu_textureCount, sizeof(mg_texture));
    if (!gpuTextures) return false;

    VkDevice device = textureHeap->device;

    // 1. Buffer temporaire couvrant tout uploadHeap
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkBufferCreateInfo bufInfo = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size  = uploadHeap->capacity,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT
    };
    if (vkCreateBuffer(device, &bufInfo, NULL, &stagingBuffer) != VK_SUCCESS) {
        free(gpuTextures);
        return false;
    }
    vkBindBufferMemory(device, stagingBuffer, uploadHeap->memory, 0);

    // 2. Allouer un CommandBuffer réutilisable pour les batches
    VkCommandBufferAllocateInfo cmdAlloc = {
        .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool        = cmdPool,
        .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1
    };
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(device, &cmdAlloc, &cmd);

    VkCommandBufferBeginInfo beginInfo = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };

    VkDeviceSize stagingCursor = 0;
    bool isRecording = false;
    bool success = true;
    *countTextures = scene->cpu_textureCount;
    for (uint32_t i = 0; i < scene->cpu_textureCount; i++) {
        const mg_cpu_texture* src = &scene->cpu_textures[i];
        if (!src->isValid || !src->pixels || src->dataSize == 0) continue;

        // Sécurité : si malgré tout une texture dépasse uploadHeap->capacity
        if (src->dataSize > uploadHeap->capacity) {
            // Optionnel : logguer une erreur ici
            continue;
        }

        // Alignement à 16 octets (requis pour BC1-BC7 / ASTC / RGBA)
        VkDeviceSize alignedStgOffset = (stagingCursor + 15) & ~((VkDeviceSize)15);

        // Si le batch actuel n'a plus assez de place, on l'envoie au GPU et on repart à 0
        if (alignedStgOffset + src->dataSize > uploadHeap->capacity) {
            if (isRecording) {
                vkEndCommandBuffer(cmd);
                VkSubmitInfo submit = {
                    .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                    .commandBufferCount = 1,
                    .pCommandBuffers    = &cmd
                };
                vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
                vkQueueWaitIdle(transferQueue);
                vkResetCommandBuffer(cmd, 0);
                isRecording = false;
            }
            stagingCursor = 0;
            alignedStgOffset = 0;
        }

        if (!isRecording) {
            vkBeginCommandBuffer(cmd, &beginInfo);
            isRecording = true;
        }

        // 3. Créer la VkImage et la sub-allouer dans vramTextureHeap
        mg_texture* dst = &gpuTextures[i];
        dst->width         = src->width;
        dst->height        = src->height;
        dst->format        = src->format;
        dst->aspectMask    = VK_IMAGE_ASPECT_COLOR_BIT;
        dst->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        VkImageCreateInfo imgInfo = {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType     = VK_IMAGE_TYPE_2D,
            .format        = src->format,
            .extent        = { src->width, src->height, 1 },
            .mipLevels     = src->mipLevels,
            .arrayLayers   = 1,
            .samples       = VK_SAMPLE_COUNT_1_BIT,
            .tiling        = VK_IMAGE_TILING_OPTIMAL,
            .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
        };
        vkCreateImage(device, &imgInfo, NULL, &dst->image);

        VkMemoryRequirements memReqs;
        vkGetImageMemoryRequirements(device, dst->image, &memReqs);
        VkDeviceSize alignedVramOffset = (textureHeap->offset + memReqs.alignment - 1) & ~(memReqs.alignment - 1);

        if (alignedVramOffset + memReqs.size > textureHeap->capacity) {
            vkDestroyImage(device, dst->image, NULL);
            dst->image = VK_NULL_HANDLE;
            success = false; // vramTextureHeap plein !
            break;
        }

        vkBindImageMemory(device, dst->image, textureHeap->memory, alignedVramOffset);
        dst->heapOffset = alignedVramOffset;
        textureHeap->offset = alignedVramOffset + memReqs.size;

        // 4. Copier les pixels CPU dans uploadHeap
        memcpy((uint8_t*)uploadHeap->mapped + alignedStgOffset, src->pixels, src->dataSize);
        stagingCursor = alignedStgOffset + src->dataSize;

        // 5. Barrière -> Copie des mipmaps -> Barrière Shader
        VkImageMemoryBarrier2 barrierToDst = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask     = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            .srcAccessMask    = 0,
            .dstStageMask     = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            .dstAccessMask    = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .oldLayout        = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout        = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .image            = dst->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        VkDependencyInfo dep1 = {
            .sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers    = &barrierToDst
        };
        vkCmdPipelineBarrier2(cmd, &dep1);

        VkBufferImageCopy* regions = malloc(sizeof(VkBufferImageCopy) * src->mipLevels);
        for (uint32_t mip = 0; mip < src->mipLevels; mip++) {
            size_t mipOffset = mg_ktx_get_mip_offset(src->handle, mip);
            regions[mip] = (VkBufferImageCopy){
                .bufferOffset     = alignedStgOffset + mipOffset,
                .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1 },
                .imageExtent      = {
                    (src->width >> mip) > 1 ? (src->width >> mip) : 1,
                    (src->height >> mip) > 1 ? (src->height >> mip) : 1,
                    1
                }
            };
        }
        vkCmdCopyBufferToImage(cmd, stagingBuffer, dst->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, src->mipLevels, regions);
        free(regions);

        VkImageMemoryBarrier2 barrierToShader = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask     = VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            .srcAccessMask    = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask     = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .dstAccessMask    = VK_ACCESS_2_SHADER_READ_BIT,
            .oldLayout        = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout        = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .image            = dst->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        VkDependencyInfo dep2 = {
            .sType                   = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers    = &barrierToShader
        };
        vkCmdPipelineBarrier2(cmd, &dep2);

        // 6. Créer la VkImageView et le VkSampler
        VkImageViewCreateInfo viewInfo = {
            .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image            = dst->image,
            .viewType         = VK_IMAGE_VIEW_TYPE_2D,
            .format           = dst->format,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, src->mipLevels, 0, 1 }
        };
        vkCreateImageView(device, &viewInfo, NULL, &dst->view);

        VkSamplerCreateInfo samplerInfo = {
            .sType            = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter        = VK_FILTER_LINEAR,
            .minFilter        = VK_FILTER_LINEAR,
            .mipmapMode       = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeV     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeW     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .mipLodBias       = 0.0f,
            .anisotropyEnable = VK_FALSE, // Passez à VK_TRUE si samplerAnisotropy est activé sur le device
            .maxAnisotropy    = 1.0f,
            .minLod           = 0.0f,
            .maxLod           = (float)src->mipLevels,
            .borderColor      = VK_BORDER_COLOR_INT_OPAQUE_BLACK
        };
        vkCreateSampler(device, &samplerInfo, NULL, &dst->sampler);
    }

    // 7. Soumettre le dernier batch restant dans le CommandBuffer
    if (isRecording) {
        vkEndCommandBuffer(cmd);
        VkSubmitInfo submit = {
            .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount = 1,
            .pCommandBuffers    = &cmd
        };
        vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
        vkQueueWaitIdle(transferQueue);
    }

    // 8. Nettoyage des ressources temporaires
    vkFreeCommandBuffers(device, cmdPool, 1, &cmd);
    vkDestroyBuffer(device, stagingBuffer, NULL);

    *outTextures = gpuTextures;
    
    return success;
}


bool mg_texture_load_ktx(
    mg_gpu_heap* deviceHeap,      // Ton heap DEVICE_LOCAL pour les images
    mg_gpu_heap* stagingHeap,     // Ton heap HOST_VISIBLE pour le transfert (ou remplace par ta fonction de copy)
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const char* filepath,
    bool isSRGB,
    bool createSampler,
    mg_texture* outTex
) {
    if (!deviceHeap || !filepath || !outTex) return false;
    memset(outTex, 0, sizeof(mg_texture));

    // 1. Charger et décoder le KTX côté CPU
    ktxTexture* kTex = NULL;
    if (ktxTexture_CreateFromNamedFile(filepath, KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &kTex) != KTX_SUCCESS) {
        return false;
    }

    if (kTex->classId == ktxTexture2_c) {
        ktxTexture2* kTex2 = (ktxTexture2*)kTex;
        if (ktxTexture2_NeedsTranscoding(kTex2)) {
            ktxTexture2_TranscodeBasis(kTex2, KTX_TTF_BC7_RGBA, 0);
        }
    }

    VkFormat format = ktxTexture_GetVkFormat(kTex);
    if (!isSRGB && format == VK_FORMAT_BC7_SRGB_BLOCK) format = VK_FORMAT_BC7_UNORM_BLOCK;
    if (isSRGB && format == VK_FORMAT_BC7_UNORM_BLOCK) format = VK_FORMAT_BC7_SRGB_BLOCK;

    outTex->width         = kTex->baseWidth;
    outTex->height        = kTex->baseHeight;
    outTex->format        = format;
    outTex->aspectMask    = VK_IMAGE_ASPECT_COLOR_BIT;
    outTex->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t mipLevels    = kTex->numLevels;

    // 2. Création de la VkImage
    VkImageCreateInfo imgInfo = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = format,
        .extent        = { outTex->width, outTex->height, 1 },
        .mipLevels     = mipLevels,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };

    if (vkCreateImage(deviceHeap->device, &imgInfo, NULL, &outTex->image) != VK_SUCCESS) {
        ktxTexture_Destroy(kTex);
        return false;
    }

    // 3. Sub-allocation linéaire dans ton mg_gpu_heap
    VkMemoryRequirements memReqs;
    vkGetImageMemoryRequirements(deviceHeap->device, outTex->image, &memReqs);

    VkDeviceSize alignedOffset = (deviceHeap->offset + memReqs.alignment - 1) & ~(memReqs.alignment - 1);
    if (alignedOffset + memReqs.size > deviceHeap->capacity) {
        vkDestroyImage(deviceHeap->device, outTex->image, NULL);
        ktxTexture_Destroy(kTex);
        return false;
    }

    vkBindImageMemory(deviceHeap->device, outTex->image, deviceHeap->memory, alignedOffset);
    outTex->heapOffset = alignedOffset;
    deviceHeap->offset = alignedOffset + memReqs.size;

    // 4. Préparation du Staging Buffer et des régions de copie (tous les mipmaps)
    ktx_size_t dataSize = ktxTexture_GetDataSize(kTex);
    uint8_t* pixels     = ktxTexture_GetData(kTex);

    // (Adapte cette partie si tu as déjà un helper mg_staging_copy_to_image)
    VkBuffer stagingBuf;
    VkBufferCreateInfo bufInfo = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size  = dataSize,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT
    };
    vkCreateBuffer(deviceHeap->device, &bufInfo, NULL, &stagingBuf);

    VkMemoryRequirements bufReqs;
    vkGetBufferMemoryRequirements(deviceHeap->device, stagingBuf, &bufReqs);
    VkDeviceSize stgOffset = (stagingHeap->offset + bufReqs.alignment - 1) & ~(bufReqs.alignment - 1);
    vkBindBufferMemory(deviceHeap->device, stagingBuf, stagingHeap->memory, stgOffset);
    memcpy(stagingHeap->mapped + stgOffset, pixels, dataSize);

    VkBufferImageCopy* regions = malloc(sizeof(VkBufferImageCopy) * mipLevels);
    for (uint32_t mip = 0; mip < mipLevels; mip++) {
        ktx_size_t mipOffset = 0;
        ktxTexture_GetImageOffset(kTex, mip, 0, 0, &mipOffset);

        regions[mip] = (VkBufferImageCopy){
            .bufferOffset      = mipOffset,
            .bufferRowLength   = 0,
            .bufferImageHeight = 0,
            .imageSubresource  = { VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1 },
            .imageOffset       = { 0, 0, 0 },
            .imageExtent       = {
                (outTex->width >> mip) > 1 ? (outTex->width >> mip) : 1,
                (outTex->height >> mip) > 1 ? (outTex->height >> mip) : 1,
                1
            }
        };
    }

    // 5. Exécution des barrières et de la copie GPU
    VkCommandBufferAllocateInfo allocInfo = {
        .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool        = cmdPool,
        .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1
    };
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(deviceHeap->device, &allocInfo, &cmd);

    VkCommandBufferBeginInfo beginInfo = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(cmd, &beginInfo);

    // Barrière 1 : UNDEFINED -> TRANSFER_DST_OPTIMAL
    VkImageMemoryBarrier barrierToDst = {
        .sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask       = 0,
        .dstAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image               = outTex->image,
        .subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrierToDst);

    vkCmdCopyBufferToImage(cmd, stagingBuf, outTex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, mipLevels, regions);

    // Barrière 2 : TRANSFER_DST_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL
    VkImageMemoryBarrier barrierToShader = {
        .sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask       = VK_ACCESS_SHADER_READ_BIT,
        .oldLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout           = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image               = outTex->image,
        .subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, mipLevels, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &barrierToShader);

    vkEndCommandBuffer(cmd);

    VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(transferQueue);

    // Nettoyage temporaire + mise à jour de l'état de mg_texture
    vkFreeCommandBuffers(deviceHeap->device, cmdPool, 1, &cmd);
    vkDestroyBuffer(deviceHeap->device, stagingBuf, NULL);
    free(regions);
    ktxTexture_Destroy(kTex);

    outTex->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    // 6. Création du VkImageView
    VkImageViewCreateInfo viewInfo = {
        .sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image            = outTex->image,
        .viewType         = VK_IMAGE_VIEW_TYPE_2D,
        .format           = outTex->format,
        .subresourceRange = { outTex->aspectMask, 0, mipLevels, 0, 1 }
    };
    vkCreateImageView(deviceHeap->device, &viewInfo, NULL, &outTex->view);

    // 7. Création optionnelle du VkSampler (respecte ton flag createSampler)
    if (createSampler) {
        VkSamplerCreateInfo samplerInfo = {
            .sType            = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter        = VK_FILTER_LINEAR,
            .minFilter        = VK_FILTER_LINEAR,
            .mipmapMode       = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeV     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeW     = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .maxLod           = (float)mipLevels,
            .anisotropyEnable = VK_TRUE,
            .maxAnisotropy    = 16.0f
        };
        vkCreateSampler(deviceHeap->device, &samplerInfo, NULL, &outTex->sampler);
    } else {
        outTex->sampler = VK_NULL_HANDLE;
    }

    return true;
}

// Retourne l'offset d'un niveau de mipmap sans exposer ktxTexture à mg_vulkan
size_t mg_ktx_get_mip_offset(mg_ktx_handle handle, uint32_t mipLevel) {
    if (!handle) return 0;
    ktx_size_t offset = 0;
    ktxTexture_GetImageOffset((ktxTexture*)handle, mipLevel, 0, 0, &offset);
    return (size_t)offset;
}

// Libère toute la RAM CPU des cpu_textures KTX une fois l'upload GPU terminé
void mg_scene_free_cpu_textures(mg_loaded_scene* scene) {
    if (!scene || !scene->cpu_textures) return;
    for (uint32_t i = 0; i < scene->cpu_textureCount; i++) {
        if (scene->cpu_textures[i].handle) {
            ktxTexture_Destroy((ktxTexture*)scene->cpu_textures[i].handle);
        }
    }
    free(scene->cpu_textures);
    scene->cpu_textures = NULL;
    scene->cpu_textureCount = 0;
}

bool mg_mesh_load_scene(mg_gpu_heap* heap, const char* path, mg_scene_part** outParts, uint32_t* outPartCount) {
    if (!heap || !path || !outParts || !outPartCount) return false;
    *outParts = NULL;
    *outPartCount = 0;

    cgltf_options options = {0};
    cgltf_data* data = NULL;

    if (cgltf_parse_file(&options, path, &data) != cgltf_result_success) return false;
    if (cgltf_load_buffers(&options, data, path) != cgltf_result_success) {
        cgltf_free(data);
        return false;
    }

    // 1. Compter le nombre total de primitives dans tous les nodes
    uint32_t totalPrims = 0;
    for (cgltf_size n = 0; n < data->nodes_count; n++) {
        if (data->nodes[n].mesh) {
            totalPrims += (uint32_t)data->nodes[n].mesh->primitives_count;
        }
    }

    if (totalPrims == 0) {
        cgltf_free(data);
        return false;
    }

    // 2. Allouer exactement le nombre de parts nécessaires
    mg_scene_part* parts = malloc(sizeof(mg_scene_part) * totalPrims);
    if (!parts) {
        cgltf_free(data);
        return false;
    }

    uint32_t count = 0;

    // 3. Charger chaque primitive
    for (cgltf_size n = 0; n < data->nodes_count; n++) {
        cgltf_node* node = &data->nodes[n];
        if (!node->mesh) continue;

        float worldMat[16];
        cgltf_node_transform_world(node, worldMat);

        for (cgltf_size p = 0; p < node->mesh->primitives_count; p++) {
            //On clear les scenes part
            memset(&parts[count], 0, sizeof(mg_scene_part));
            bool start_aabb = true;

            cgltf_primitive* prim = &node->mesh->primitives[p];
            cgltf_accessor *posAcc = NULL, *normAcc = NULL, *uvAcc = NULL;

            for (cgltf_size a = 0; a < prim->attributes_count; a++) {
                cgltf_attribute* attr = &prim->attributes[a];
                if (attr->type == cgltf_attribute_type_position) posAcc = attr->data;
                if (attr->type == cgltf_attribute_type_normal)   normAcc = attr->data;
                if (attr->type == cgltf_attribute_type_texcoord && attr->index == 0) uvAcc = attr->data;
            }
            if (!posAcc || !prim->indices) continue;

            uint32_t vCount = (uint32_t)posAcc->count;
            uint32_t iCount = (uint32_t)prim->indices->count;

            mg_vertex_3d* verts = malloc(sizeof(mg_vertex_3d) * vCount);
            uint32_t* indices   = malloc(sizeof(uint32_t) * iCount);

            for (uint32_t i = 0; i < vCount; i++) {
                cgltf_accessor_read_float(posAcc, i, verts[i].pos, 3);
                
                if (normAcc) cgltf_accessor_read_float(normAcc, i, verts[i].normal, 3);
                else         { verts[i].normal[0] = 0.0f; verts[i].normal[1] = 1.0f; verts[i].normal[2] = 0.0f; }

                if (uvAcc)   cgltf_accessor_read_float(uvAcc, i, verts[i].uv, 2);
                else         { verts[i].uv[0] = 0.0f; verts[i].uv[1] = 0.0f; }
            }

            for (uint32_t i = 0; i < iCount; i++) {
                indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
            }

            if (mg_mesh_create(heap, verts, vCount, indices, iCount, &parts[count].mesh)) {
                memcpy(parts[count].model, worldMat, sizeof(float) * 16);
                count++;
            }

            free(verts);
            free(indices);
        }
    }

    cgltf_free(data);

    if (count == 0) {
        free(parts);
        return false;
    }

    *outParts = parts;
    *outPartCount = count;
    return true;
}

void mg_scene_free_cpu_data(mg_loaded_scene* scene) {
    if (!scene) return;
    if (scene->cpu_textures) {
        for (uint32_t i = 0; i < scene->cpu_textureCount; i++) {
            if (scene->cpu_textures[i].handle) {
                ktxTexture_Destroy((ktxTexture*)scene->cpu_textures[i].handle);
            }
            else 
            if (scene->cpu_textures[i].pixels) free((void*)scene->cpu_textures[i].pixels);
        }
        free(scene->cpu_textures);
        scene->cpu_textures = NULL;
        scene->cpu_textureCount = 0;
    }
}

void mg_scene_free_materials_data(mg_loaded_scene* scene) {
     if (scene->cpu_materials) {
        free(scene->cpu_materials);
        scene->cpu_materials = NULL;
        scene->cpu_materialCount = 0;
    }
}

#include <stdlib.h>

int mg_compare_part_by_material(const void* a, const void* b) {
    const mg_scene_part* partA = (const mg_scene_part*)a;
    const mg_scene_part* partB = (const mg_scene_part*)b;

    // 1. D'abord séparer les Opaques purs (0) des Alpha-Masked (1)
    if (partA->isAlphaMasked != partB->isAlphaMasked) {
        return (partA->isAlphaMasked > partB->isAlphaMasked) - 
               (partA->isAlphaMasked < partB->isAlphaMasked);
    }

    // 2. Ensuite regrouper par materialIndex à l'intérieur de chaque groupe
    return (partA->materialIndex > partB->materialIndex) - 
           (partA->materialIndex < partB->materialIndex);
}

// À appeler une fois à la fin de ton chargement :
void mg_parts_cpu_materials_sort(mg_scene_part** parts, uint32_t count) {
    if (count > 1) {
        qsort((*parts), count, sizeof(mg_scene_part), mg_compare_part_by_material);
    }
}

bool mg_scene_load(mg_gpu_heap* bufferHeap, const char* path, mg_loaded_scene* outScene) {
    if (!bufferHeap || !path || !outScene) return false;
    memset(outScene, 0, sizeof(mg_loaded_scene));

    cgltf_options options = {0};
    cgltf_data* data = NULL;

    if (cgltf_parse_file(&options, path, &data) != cgltf_result_success) return false;
    if (cgltf_load_buffers(&options, data, path) != cgltf_result_success) {
        cgltf_free(data);
        return false;
    }

    // --- A. CHARGEMENT DES TEXTURES KTX EN RAM ---
    char baseDir[512] = {0};
    const char* lastSlash = strrchr(path, '/');
    if (!lastSlash) lastSlash = strrchr(path, '\\');
    if (lastSlash) {
        size_t len = (size_t)(lastSlash - path + 1);
        if (len < sizeof(baseDir)) memcpy(baseDir, path, len);
    }

    outScene->cpu_textureCount = (uint32_t)data->textures_count;
    if (outScene->cpu_textureCount > 0) {
        outScene->cpu_textures = calloc(outScene->cpu_textureCount, sizeof(mg_cpu_texture));
        for (cgltf_size t = 0; t < data->textures_count; t++) {
            cgltf_texture* tex = &data->textures[t];
            cgltf_image* img = tex->basisu_image ? tex->basisu_image : tex->image;
            if (!img || !img->uri) continue;

            bool isSRGB = false;
            for (cgltf_size m = 0; m < data->materials_count; m++) {
                cgltf_material* mat = &data->materials[m];
                if (mat->has_pbr_metallic_roughness && mat->pbr_metallic_roughness.base_color_texture.texture == tex) isSRGB = true;
                if (mat->emissive_texture.texture == tex) isSRGB = true;
            }

            char fullPath[1024];
            snprintf(fullPath, sizeof(fullPath), "%s%s", baseDir, img->uri);

            ktxTexture* kTex = NULL;
            if (ktxTexture_CreateFromNamedFile(fullPath, KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &kTex) == KTX_SUCCESS) {
                if (kTex->classId == ktxTexture2_c) {
                    ktxTexture2* kTex2 = (ktxTexture2*)kTex;
                    if (ktxTexture2_NeedsTranscoding(kTex2)) {
                        ktxTexture2_TranscodeBasis(kTex2, KTX_TTF_BC7_RGBA, 0);
                    }
                }

                VkFormat fmt = ktxTexture_GetVkFormat(kTex);
                if (!isSRGB && fmt == VK_FORMAT_BC7_SRGB_BLOCK) fmt = VK_FORMAT_BC7_UNORM_BLOCK;
                if (isSRGB && fmt == VK_FORMAT_BC7_UNORM_BLOCK) fmt = VK_FORMAT_BC7_SRGB_BLOCK;

                mg_cpu_texture* dst = &outScene->cpu_textures[t];
                dst->handle    = (mg_ktx_handle)kTex;
                dst->format    = fmt;
                dst->width     = kTex->baseWidth;
                dst->height    = kTex->baseHeight;
                dst->mipLevels = kTex->numLevels;
                dst->dataSize  = ktxTexture_GetDataSize(kTex);
                dst->pixels    = ktxTexture_GetData(kTex);
                dst->isValid   = true;

                outScene->totalTextureBytes += dst->dataSize + 65536;
            }
            else {
                    int w = 0, h = 0, channels = 0;
                    uint8_t* pixels = stbi_load(fullPath, &w, &h, &channels, STBI_rgb_alpha);
                    if (pixels) {
                        mg_cpu_texture* dst = &outScene->cpu_textures[t];
                        dst->handle    = NULL;
                        dst->width     = (uint32_t)w;
                        dst->height    = (uint32_t)h;
                        dst->mipLevels = 1;
                        dst->format    = isSRGB ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
                        dst->dataSize  = (size_t)w * (size_t)h * 4;
                        dst->pixels    = malloc(dst->dataSize);
                        memcpy((void*)dst->pixels, pixels, dst->dataSize);
                        dst->isValid   = true;

                        outScene->totalTextureBytes += dst->dataSize + 65536;
                        stbi_image_free(pixels);
                }
            }
        }
    }

    // --- B. EXTRACTION DES MATÉRIAUX ---
    outScene->cpu_materialCount = (uint32_t)data->materials_count;
    if (outScene->cpu_materialCount > 0) {
        outScene->cpu_materials = calloc(outScene->cpu_materialCount, sizeof(mg_cpu_material));
        for (cgltf_size m = 0; m < data->materials_count; m++) {
            cgltf_material* src = &data->materials[m];
            mg_cpu_material* dst = &outScene->cpu_materials[m];

            if (src->name) strncpy(dst->name, src->name, sizeof(dst->name) - 1);
            else snprintf(dst->name, sizeof(dst->name), "Material_%zu", m);

           
       
       
            dst->baseColorTexIndex = -1;
            dst->normalTexIndex    = -1;
            dst->ormTexIndex       = -1;
            dst->baseColorFactor[0] = 1.0f; dst->baseColorFactor[1] = 1.0f;
            dst->baseColorFactor[2] = 1.0f; dst->baseColorFactor[3] = 1.0f;
            dst->metallicFactor  = 1.0f;
            dst->roughnessFactor = 1.0f;
            dst->doubleSided = src->double_sided;
            dst->alphaMask   = (src->alpha_mode == cgltf_alpha_mode_mask);

            dst->transmissionFactor = 0.0f;
            if (src->has_transmission) {
                dst->transmissionFactor = src->transmission.transmission_factor;
            }
            if (src->has_pbr_metallic_roughness) {
                memcpy(dst->baseColorFactor, src->pbr_metallic_roughness.base_color_factor, sizeof(float) * 4);
                dst->metallicFactor  = src->pbr_metallic_roughness.metallic_factor;
                dst->roughnessFactor = src->pbr_metallic_roughness.roughness_factor;

                if (src->pbr_metallic_roughness.base_color_texture.texture) {
                    dst->baseColorTexIndex = (int32_t)(src->pbr_metallic_roughness.base_color_texture.texture - data->textures);
                }
                if (src->pbr_metallic_roughness.metallic_roughness_texture.texture) {
                    dst->ormTexIndex = (int32_t)(src->pbr_metallic_roughness.metallic_roughness_texture.texture - data->textures);
                }
            }
            if (src->normal_texture.texture) {
                dst->normalTexIndex = (int32_t)(src->normal_texture.texture - data->textures);
            }
        }
    }

    // --- C. TON CODE EXISTANT DE CHARGEMENT DES MESHES ---
    uint32_t totalPrims = 0;
    for (cgltf_size n = 0; n < data->nodes_count; n++) {
        if (data->nodes[n].mesh) totalPrims += (uint32_t)data->nodes[n].mesh->primitives_count;
    }
    if (totalPrims == 0) {
        mg_scene_free_cpu_data(outScene);
        cgltf_free(data);
        return false;
    }

    
    outScene->partCount0 = 0;
    outScene->partCount1 = 0;
    
    uint32_t first_alpha = 0;
    uint32_t total_node = 0;
    for (cgltf_size n = 0; n < data->nodes_count; n++) {
        cgltf_node* node = &data->nodes[n];
        if (!node->mesh) continue;
        if (!node->mesh->primitives) continue;
        for (cgltf_size p = 0; p < node->mesh->primitives_count; p++) {

            if (!node->mesh->primitives->material) continue;
            if (node->mesh->primitives->material->has_transmission)first_alpha++;
            total_node++;
        }
    }
    
    mg_scene_part* parts_opaque = malloc(sizeof(mg_scene_part) * (total_node - first_alpha));
    mg_scene_part* parts_transparent = malloc(sizeof(mg_scene_part) * first_alpha);
    mg_scene_part* parts_edited = NULL;
    
    for (cgltf_size n = 0; n < data->nodes_count; n++) {
        cgltf_node* node = &data->nodes[n];
        if (!node->mesh) continue;

        float worldMat[16];
        cgltf_node_transform_world(node, worldMat);

        for (cgltf_size p = 0; p < node->mesh->primitives_count; p++) {
            cgltf_primitive* prim = &node->mesh->primitives[p];

            if(prim && prim->material)
                if (!prim->material->has_transmission)
                        parts_edited = &parts_opaque[outScene->partCount0];
                    else
                        parts_edited = &parts_transparent[outScene->partCount1];
            bool start_aabb = true;
            memset(parts_edited, 0, sizeof(mg_scene_part));

            cgltf_accessor *posAcc = NULL, *normAcc = NULL, *uvAcc = NULL;

            for (cgltf_size a = 0; a < prim->attributes_count; a++) {
            
            cgltf_attribute* attr = &prim->attributes[a];
                if (attr->type == cgltf_attribute_type_position) posAcc = attr->data;
                if (attr->type == cgltf_attribute_type_normal)   normAcc = attr->data;
                if (attr->type == cgltf_attribute_type_texcoord && attr->index == 0) uvAcc = attr->data;
            }
            if (!posAcc || !prim->indices) continue;

           
               
            uint32_t vCount = (uint32_t)posAcc->count;
            uint32_t iCount = (uint32_t)prim->indices->count;

            mg_vertex_3d* verts = malloc(sizeof(mg_vertex_3d) * vCount);
            uint32_t* indices   = malloc(sizeof(uint32_t) * iCount);

            for (uint32_t i = 0; i < vCount; i++) {
                cgltf_accessor_read_float(posAcc, i, verts[i].pos, 3);
                if(start_aabb)
                {
                    (*parts_edited).aa[0] = verts[i].pos[0];
                    (*parts_edited).aa[1] = verts[i].pos[1];
                    (*parts_edited).aa[2] = verts[i].pos[2];
                    (*parts_edited).bb[0] = verts[i].pos[0];
                    (*parts_edited).bb[1] = verts[i].pos[1];
                    (*parts_edited).bb[2] = verts[i].pos[2];
                    start_aabb = false;
                }
                else
                {
                    if(verts[i].pos[0] < (*parts_edited).aa[0])(*parts_edited).aa[0] = verts[i].pos[0];
                    if(verts[i].pos[1] < (*parts_edited).aa[1])(*parts_edited).aa[1] = verts[i].pos[1];
                    if(verts[i].pos[2] < (*parts_edited).aa[2])(*parts_edited).aa[2] = verts[i].pos[2];
                    if(verts[i].pos[0] > (*parts_edited).bb[0])(*parts_edited).bb[0] = verts[i].pos[0];
                    if(verts[i].pos[1] > (*parts_edited).bb[1])(*parts_edited).bb[1] = verts[i].pos[1];
                    if(verts[i].pos[2] > (*parts_edited).bb[2])(*parts_edited).bb[2] = verts[i].pos[2];
                }
                if (normAcc) cgltf_accessor_read_float(normAcc, i, verts[i].normal, 3);
                else         { verts[i].normal[0] = 0.0f; verts[i].normal[1] = 1.0f; verts[i].normal[2] = 0.0f; }

                if (uvAcc)   cgltf_accessor_read_float(uvAcc, i, verts[i].uv, 2);
                else         { verts[i].uv[0] = 0.0f; verts[i].uv[1] = 0.0f; }
            }

            for (uint32_t i = 0; i < iCount; i++) {
                indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
            }

            if (prim->material)
            {
                if (!prim->material->has_transmission) {

                    if (mg_mesh_create(bufferHeap, verts, vCount, indices, iCount, &parts_opaque[outScene->partCount0].mesh)) {
                    memcpy(parts_opaque[outScene->partCount0].model, worldMat, sizeof(float) * 16);
                    parts_opaque[outScene->partCount0].materialIndex = prim->material ? (int32_t)(prim->material - data->materials) : -1;
                    parts_opaque[outScene->partCount0].isAlphaMasked = (prim->material->alpha_mode == cgltf_alpha_mode_mask);
                    outScene->partCount0++;
                    }
                }
                else {

                    if (mg_mesh_create(bufferHeap, verts, vCount, indices, iCount, &parts_transparent[outScene->partCount1].mesh)) {
                    memcpy(parts_transparent[outScene->partCount1].model, worldMat, sizeof(float) * 16);
                    parts_transparent[outScene->partCount1].materialIndex = prim->material ? (int32_t)(prim->material - data->materials) : -1;
                    parts_transparent[outScene->partCount1].isAlphaMasked = (prim->material->alpha_mode == cgltf_alpha_mode_mask);
                     outScene->partCount1++;
                    }
                }
            }

            free(verts);
            free(indices);
        }
    }

    cgltf_free(data);
    
    outScene->parts_opaque = parts_opaque;
    outScene->parts_transparent = parts_transparent;

    mg_parts_cpu_materials_sort(&outScene->parts_opaque,outScene->partCount0);
    mg_parts_cpu_materials_sort(&outScene->parts_transparent,outScene->partCount1);
   
    return (outScene->partCount0 > 0);
}

bool mg_texture_create_1x1(
    mg_gpu_heap* textureHeap,
    mg_gpu_heap* uploadHeap,
    VkQueue transferQueue,
    VkCommandPool cmdPool,
    const uint8_t rgba[4],
    VkFormat format,
    mg_texture* outTex
) {
    memset(outTex, 0, sizeof(mg_texture));
    outTex->width         = 1;
    outTex->height        = 1;
    outTex->format        = format;
    outTex->aspectMask    = VK_IMAGE_ASPECT_COLOR_BIT;
    outTex->currentLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    // 1. Créer la VkImage 1x1
    VkImageCreateInfo imgInfo = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = format,
        .extent        = { 1, 1, 1 },
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    if (vkCreateImage(textureHeap->device, &imgInfo, NULL, &outTex->image) != VK_SUCCESS) return false;

    // 2. Sub-allouer dans vramTextureHeap
    VkMemoryRequirements memReqs;
    vkGetImageMemoryRequirements(textureHeap->device, outTex->image, &memReqs);
    VkDeviceSize alignedOffset = (textureHeap->offset + memReqs.alignment - 1) & ~(memReqs.alignment - 1);
    vkBindImageMemory(textureHeap->device, outTex->image, textureHeap->memory, alignedOffset);
    outTex->heapOffset = alignedOffset;
    textureHeap->offset = alignedOffset + memReqs.size;

    // 3. Staging buffer temporaire (4 octets)
    VkBuffer stagingBuf;
    VkBufferCreateInfo bufInfo = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
    vkCreateBuffer(textureHeap->device, &bufInfo, NULL, &stagingBuf);

    VkMemoryRequirements bufReqs;
    vkGetBufferMemoryRequirements(textureHeap->device, stagingBuf, &bufReqs);
    VkDeviceSize stgOffset = (uploadHeap->offset + bufReqs.alignment - 1) & ~(bufReqs.alignment - 1);
    vkBindBufferMemory(textureHeap->device, stagingBuf, uploadHeap->memory, stgOffset);
    memcpy(uploadHeap->mapped + stgOffset, rgba, 4);

    // 4. Copie + Barrières (UNDEFINED -> TRANSFER_DST -> SHADER_READ_ONLY)
    VkCommandBufferAllocateInfo allocInfo = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cmdPool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(textureHeap->device, &allocInfo, &cmd);

    VkCommandBufferBeginInfo beginInfo = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(cmd, &beginInfo);

    VkImageMemoryBarrier b1 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .image = outTex->image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b1);

    VkBufferImageCopy region = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { 1, 1, 1 } };
    vkCmdCopyBufferToImage(cmd, stagingBuf, outTex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    VkImageMemoryBarrier b2 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .image = outTex->image, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);

    vkEndCommandBuffer(cmd);
    VkSubmitInfo submit = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
    vkQueueSubmit(transferQueue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(transferQueue);

    vkFreeCommandBuffers(textureHeap->device, cmdPool, 1, &cmd);
    vkDestroyBuffer(textureHeap->device, stagingBuf, NULL);
    outTex->currentLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    // 5. ImageView + Sampler
    VkImageViewCreateInfo viewInfo = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = outTex->image, .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = format, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCreateImageView(textureHeap->device, &viewInfo, NULL, &outTex->view);

    VkSamplerCreateInfo samplerInfo = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT, .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT
    };
    vkCreateSampler(textureHeap->device, &samplerInfo, NULL, &outTex->sampler);
    return true;
}



