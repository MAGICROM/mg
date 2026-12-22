#include "mg_layout.h"
#include <stdlib.h>
#include <string.h>

static VkDescriptorType mg_to_vk_descriptor_type(mg_slot_type type) {
    switch (type) {
        case MG_SLOT_DYNAMIC_UBO:    return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        case MG_SLOT_STORAGE_BUFFER: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        case MG_SLOT_STORAGE_IMAGE:  return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; // <-- Ajoute cette ligne
        case MG_SLOT_TEXTURE_2D:
        default:                     return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    }
}

bool mg_create_set_layout(
    VkDevice device,
    const mg_set_binding_desc* bindings,
    uint32_t bindingCount,
    mg_set_layout* outSetLayout
) {
    memset(outSetLayout, 0, sizeof(mg_set_layout));

    VkDescriptorSetLayoutBinding* vkBindings = NULL;
    if (bindingCount > 0) {
        vkBindings = calloc(bindingCount, sizeof(VkDescriptorSetLayoutBinding));
        if (!vkBindings) return false;

        for (uint32_t i = 0; i < bindingCount; i++) {
            vkBindings[i].binding = bindings[i].binding;
            vkBindings[i].descriptorType = mg_to_vk_descriptor_type(bindings[i].type);
            vkBindings[i].descriptorCount = (bindings[i].count > 0) ? bindings[i].count : 1;
            vkBindings[i].stageFlags = bindings[i].stages;

            if (bindings[i].type == MG_SLOT_DYNAMIC_UBO) {
                outSetLayout->dynamicUboCount++;
            }
        }
    }

    VkDescriptorSetLayoutCreateInfo setInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = bindingCount,
        .pBindings = vkBindings
    };

    VkResult res = vkCreateDescriptorSetLayout(device, &setInfo, NULL, &outSetLayout->handle);
    free(vkBindings);
    return (res == VK_SUCCESS);
}

void mg_set_layout_destroy(VkDevice device, mg_set_layout* setLayout) {
    if (setLayout && setLayout->handle != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, setLayout->handle, NULL);
        setLayout->handle = VK_NULL_HANDLE;
        setLayout->dynamicUboCount = 0;
    }
}

void mg_descriptor_update(
    VkDevice device,
    mg_frame_ring* ring,
    VkDescriptorSet dstSet,
    const mg_binding_write* writes,
    uint32_t writeCount
) {
    if (writeCount == 0 || !writes) return;

    VkWriteDescriptorSet* vkWrites = calloc(writeCount, sizeof(VkWriteDescriptorSet));
    VkDescriptorBufferInfo* bufInfos = calloc(writeCount, sizeof(VkDescriptorBufferInfo));
    VkDescriptorImageInfo* imgInfos = calloc(writeCount, sizeof(VkDescriptorImageInfo));

    if (!vkWrites || !bufInfos || !imgInfos) {
        free(vkWrites); free(bufInfos); free(imgInfos);
        return;
    }

    for (uint32_t i = 0; i < writeCount; i++) {
        vkWrites[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        vkWrites[i].dstSet = dstSet;
        vkWrites[i].dstBinding = writes[i].binding;
        vkWrites[i].descriptorCount = 1;
        vkWrites[i].descriptorType = mg_to_vk_descriptor_type(writes[i].type);

        if (writes[i].type == MG_SLOT_DYNAMIC_UBO || writes[i].type == MG_SLOT_STORAGE_BUFFER) {
            VkBuffer targetBuf = writes[i].buffer;
            if (targetBuf == VK_NULL_HANDLE && writes[i].type == MG_SLOT_DYNAMIC_UBO && ring) {
                targetBuf = ring->buffer;
            }
            bufInfos[i].buffer = targetBuf;
            bufInfos[i].offset = writes[i].offset;
            bufInfos[i].range = writes[i].range;
            vkWrites[i].pBufferInfo = &bufInfos[i];
        } else {
            imgInfos[i].sampler = writes[i].sampler;
            imgInfos[i].imageView = writes[i].imageView;
            imgInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkWrites[i].pImageInfo = &imgInfos[i];
        }
    }

    vkUpdateDescriptorSets(device, writeCount, vkWrites, 0, NULL);

    free(vkWrites);
    free(bufInfos);
    free(imgInfos);
}

VkDescriptorSet mg_descriptor_create(
    VkDevice device,
    VkDescriptorPool pool,
    mg_frame_ring* ring,
    const VkDescriptorSetLayout* p_setLayout,
    const mg_binding_write* writes,
    uint32_t writeCount
) {
    VkDescriptorSetAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool,
        .descriptorSetCount = 1,
        .pSetLayouts = p_setLayout
    };

    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(device, &allocInfo, &set) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    mg_descriptor_update(device, ring, set, writes, writeCount);
    return set;
}

bool mg_create_pipelayout(
    VkDevice device,
    const mg_set_layout* setLayouts,
    uint32_t setCount,
    uint32_t pushConstantBytes,
    VkShaderStageFlags pushStages,
    mg_pipeline_signature* outSignature
) {
    memset(outSignature, 0, sizeof(mg_pipeline_signature));
    if (setCount > MG_MAX_DESCRIPTOR_SETS) return false;

    VkDescriptorSetLayout internalsetLayouts[MG_MAX_DESCRIPTOR_SETS] = { 0 };
    for (uint32_t i = 0; i < setCount; i++) {
        outSignature->sets[i] = setLayouts[i];
        internalsetLayouts[i] = setLayouts[i].handle;
    }
    outSignature->setCount = setCount;

    VkPushConstantRange pushRange = {
        .stageFlags = pushStages,
        .offset = 0,
        .size = pushConstantBytes
    };

    VkPipelineLayoutCreateInfo pipeLayoutInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = setCount,
        .pSetLayouts = (setCount > 0) ? internalsetLayouts : NULL,
        .pushConstantRangeCount = (pushConstantBytes > 0) ? 1 : 0,
        .pPushConstantRanges = (pushConstantBytes > 0) ? &pushRange : NULL
    };

    return (vkCreatePipelineLayout(device, &pipeLayoutInfo, NULL, &outSignature->pipelineLayout) == VK_SUCCESS);
}

void mg_signature_destroy(VkDevice device, mg_pipeline_signature* signature) {
    if (signature && signature->pipelineLayout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, signature->pipelineLayout, NULL);
        signature->pipelineLayout = VK_NULL_HANDLE;
    }
}

// --- IMPLÉMENTATION DE L'API DE COMPATIBILITÉ ---

bool mg_layout_build(
    VkDevice device,
    VkDescriptorPool pool,
    mg_frame_ring* ring,
    const mg_layout_slot* slots,
    uint32_t slotCount,
    uint32_t pushConstantBytes,
    VkShaderStageFlags pushStages,
    mg_shader_layout* outLayout
) {
    memset(outLayout, 0, sizeof(mg_shader_layout));

    uint32_t allocCount = (slotCount > 0) ? slotCount : 1;
    mg_set_binding_desc* descs = calloc(allocCount, sizeof(mg_set_binding_desc));
    mg_binding_write* writes = calloc(allocCount, sizeof(mg_binding_write));
    if (!descs || !writes) {
        free(descs); free(writes);
        return false;
    }

    for (uint32_t i = 0; i < slotCount; i++) {
        descs[i].binding = slots[i].binding;
        descs[i].type = slots[i].type;
        descs[i].stages = slots[i].stages;
        descs[i].count = 1;

        writes[i].binding = slots[i].binding;
        writes[i].type = slots[i].type;
        writes[i].range = slots[i].uboStructSize;
        writes[i].imageView = slots[i].imageView;
        writes[i].sampler = slots[i].sampler;
    }

    mg_set_layout setLayout;
    if (!mg_create_set_layout(device, descs, slotCount, &setLayout)) {
        free(descs); free(writes);
        return false;
    }

    VkDescriptorSet set = mg_descriptor_create(device, pool, ring, &setLayout.handle, writes, slotCount);
    if (set == VK_NULL_HANDLE) {
        mg_set_layout_destroy(device, &setLayout);
        free(descs); free(writes);
        return false;
    }

    mg_pipeline_signature sig;
    if (!mg_create_pipelayout(device, &setLayout, 1, pushConstantBytes, pushStages, &sig)) {
        mg_set_layout_destroy(device, &setLayout);
        free(descs); free(writes);
        return false;
    }

    outLayout->setLayout = setLayout.handle;
    outLayout->descriptorSet = set;
    outLayout->pipelineLayout = sig.pipelineLayout;
    outLayout->dynamicUboCount = setLayout.dynamicUboCount;

    free(descs);
    free(writes);
    return true;
}

void mg_layout_destroy(VkDevice device, mg_shader_layout* layout) {
    if (!layout) return;
    if (layout->pipelineLayout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout->pipelineLayout, NULL);
        layout->pipelineLayout = VK_NULL_HANDLE;
    }
    if (layout->setLayout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, layout->setLayout, NULL);
        layout->setLayout = VK_NULL_HANDLE;
    }
    layout->descriptorSet = VK_NULL_HANDLE;
    layout->dynamicUboCount = 0;
}
