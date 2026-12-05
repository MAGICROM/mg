#include "mg_material.h"
#include <string.h>
#include <stdio.h>

bool mg_material_create(
    VkDevice device,
    VkDescriptorPool pool,
    const char* name,
    VkPipeline pipeline,
    const mg_pipeline_signature* signature,
    const mg_binding_write* resources,
    uint32_t resourceCount,
    mg_material* outMat
) {
    if (!outMat || !signature || pipeline == VK_NULL_HANDLE) return false;
    memset(outMat, 0, sizeof(mg_material));

    if (name) {
        snprintf(outMat->name, sizeof(outMat->name), "%s", name);
    }

    outMat->pipeline = pipeline;
    outMat->pipelineLayout = signature->pipelineLayout;

    // Si la signature possède un Set 1 (matériau), on l'instancie avec les ressources fournies
    if (signature->setCount > 1 && signature->sets[1].handle != VK_NULL_HANDLE) {
        outMat->materialSet = mg_descriptor_create(
            device, pool, NULL,
            &signature->sets[1],
            resources, resourceCount
        );
        if (outMat->materialSet == VK_NULL_HANDLE) {
            return false;
        }
    }

    return true;
}

void mg_material_set_resources(
    VkDevice device,
    mg_material* mat,
    const mg_binding_write* resources,
    uint32_t resourceCount
) {
    if (!mat || mat->materialSet == VK_NULL_HANDLE) return;
    mg_descriptor_update(device, NULL, mat->materialSet, resources, resourceCount);
}

void mg_render_begin_pass(
    mg_render_pass_ctx* ctx,
    VkCommandBuffer cmd,
    VkPipelineLayout globalLayout,
    VkDescriptorSet globalSet,
    uint32_t globalDynamicOffset
) {
    memset(ctx, 0, sizeof(mg_render_pass_ctx));
    ctx->cmd = cmd;
    ctx->globalSet = globalSet;
    ctx->globalDynamicOffset = globalDynamicOffset;

    if (globalSet != VK_NULL_HANDLE && globalLayout != VK_NULL_HANDLE) {
        mg_descriptor_bind(
            cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
            globalLayout, 0, globalSet,
            1, &globalDynamicOffset
        );
    }
}

void mg_render_bind_material(
    mg_render_pass_ctx* ctx,
    const mg_material* mat,
    const mg_object_push_constants* objData
) {
    if (!ctx || !mat) return;

    // 1. State sorting : on ne rebinde le pipeline que s'il a changé
    if (ctx->boundPipeline != mat->pipeline) {
        vkCmdBindPipeline(ctx->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, mat->pipeline);
        ctx->boundPipeline = mat->pipeline;
    }

    // 2. Bind du Set 1 (textures du matériau) uniquement s'il a changé
    if (mat->materialSet != VK_NULL_HANDLE && ctx->boundMaterialSet != mat->materialSet) {
        mg_descriptor_bind(
            ctx->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
            mat->pipelineLayout, 1, mat->materialSet,
            0, NULL
        );
        ctx->boundMaterialSet = mat->materialSet;
    }

    // 3. Push Constants (combine les paramètres de l'objet + ceux du matériau)
    if (objData) {
        mg_object_push_constants pc = *objData;
        memcpy(pc.params, mat->params, sizeof(pc.params));

        vkCmdPushConstants(
            ctx->cmd,
            mat->pipelineLayout,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            0, sizeof(mg_object_push_constants), &pc
        );
    }
}
