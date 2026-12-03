#include "mg_layout.h"
#include <stdlib.h>
#include <string.h>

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

    VkDescriptorSetLayoutBinding* bindings = calloc(slotCount, sizeof(VkDescriptorSetLayoutBinding));
    VkWriteDescriptorSet* writes = calloc(slotCount, sizeof(VkWriteDescriptorSet));
    VkDescriptorBufferInfo* bufInfos = calloc(slotCount, sizeof(VkDescriptorBufferInfo));
    VkDescriptorImageInfo* imgInfos = calloc(slotCount, sizeof(VkDescriptorImageInfo));

    // 1. Préparer les bindings du DescriptorSetLayout
    for (uint32_t i = 0; i < slotCount; i++) {
        bindings[i].binding = slots[i].binding;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = slots[i].stages;

        if (slots[i].type == MG_SLOT_DYNAMIC_UBO) {
            bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            outLayout->dynamicUboCount++;
        } else {
            bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        }
    }

    VkDescriptorSetLayoutCreateInfo setInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = slotCount,
        .pBindings = bindings
    };

    if (vkCreateDescriptorSetLayout(device, &setInfo, NULL, &outLayout->setLayout) != VK_SUCCESS) {
        goto cleanup_error;
    }

    // 2. Allouer l'unique DescriptorSet
    VkDescriptorSetAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool,
        .descriptorSetCount = 1,
        .pSetLayouts = &outLayout->setLayout
    };

    if (vkAllocateDescriptorSets(device, &allocInfo, &outLayout->descriptorSet) != VK_SUCCESS) {
        goto cleanup_error;
    }

    // 3. Peupler automatiquement le DescriptorSet (liaison avec mg_frame_ring et les textures)
    for (uint32_t i = 0; i < slotCount; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = outLayout->descriptorSet;
        writes[i].dstBinding = slots[i].binding;
        writes[i].descriptorCount = 1;

        if (slots[i].type == MG_SLOT_DYNAMIC_UBO) {
            bufInfos[i].buffer = ring->buffer;
            bufInfos[i].offset = 0; // L'offset réel sera passé dynamiquement au draw !
            bufInfos[i].range = slots[i].uboStructSize;

            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            writes[i].pBufferInfo = &bufInfos[i];
        } else {
            imgInfos[i].sampler = slots[i].sampler;
            imgInfos[i].imageView = slots[i].imageView;
            imgInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[i].pImageInfo = &imgInfos[i];
        }
    }

    if (slotCount > 0) {
        vkUpdateDescriptorSets(device, slotCount, writes, 0, NULL);
    }

    // 4. Créer le PipelineLayout (avec Push Constants optionnels)
    VkPushConstantRange pushRange = {
        .stageFlags = pushStages,
        .offset = 0,
        .size = pushConstantBytes
    };

    VkPipelineLayoutCreateInfo pipeLayoutInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &outLayout->setLayout,
        .pushConstantRangeCount = (pushConstantBytes > 0) ? 1 : 0,
        .pPushConstantRanges = (pushConstantBytes > 0) ? &pushRange : NULL
    };

    if (vkCreatePipelineLayout(device, &pipeLayoutInfo, NULL, &outLayout->pipelineLayout) != VK_SUCCESS) {
        goto cleanup_error;
    }

    free(bindings); free(writes); free(bufInfos); free(imgInfos);
    return true;

cleanup_error:
    free(bindings); free(writes); free(bufInfos); free(imgInfos);
    mg_layout_destroy(device, outLayout);
    return false;
}

void mg_layout_destroy(VkDevice device, mg_shader_layout* layout) {
    if (!layout) return;
    if (layout->pipelineLayout) vkDestroyPipelineLayout(device, layout->pipelineLayout, NULL);
    if (layout->setLayout) vkDestroyDescriptorSetLayout(device, layout->setLayout, NULL);
    memset(layout, 0, sizeof(mg_shader_layout));
}
