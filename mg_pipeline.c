#include "mg_pipeline.h"

enum maxous
{
    MAX_PIPELINES = 32,
    MAX_LAYOUTS = 16,
    MAX_SETS = 64,
    MAD_MAX = 64
};


uint32_t            flags[MAD_MAX] = {0};

VkPipeline          pipelines[MAX_PIPELINES] = {0};
uint32_t next_pipe      = 0UL;

VkPipelineLayout    layouts[MAX_LAYOUTS] = {0};
uint32_t next_layout    = 0UL;

VkDescriptorSetLayout setLayouts[16];
uint32_t rawsetCount = 0;

VkDescriptorSet     sets[MAX_SETS] = {0};
uint32_t next_set       = 0UL;


VkPipeline mg_pipeline_create(VkDevice device, const mg_pipeline_desc* desc, VkPipelineLayout rawPipelineLayout) {
    if (!desc) {
        return VK_NULL_HANDLE;
    }

    if (desc->signature) {
        rawPipelineLayout = desc->signature->pipelineLayout;
    } else if (desc->layout) {
        rawPipelineLayout = desc->layout->pipelineLayout;
    }
    

    // Valeurs de travail (initialisées depuis desc, puis ajustées si un preset est choisi)
    VkPrimitiveTopology topology = desc->topology ? desc->topology : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkCullModeFlags cullMode     = desc->cullMode;
    VkFrontFace frontFace        = desc->frontFace ? desc->frontFace : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    VkCompareOp depthCompareOp   = desc->depthCompareOp ? desc->depthCompareOp : VK_COMPARE_OP_LESS;
    VkPolygonMode polygonMode    = VK_POLYGON_MODE_FILL;
    bool enableBlend             = desc->enableBlend;
    bool enableDepthTest         = desc->enableDepthTest;
    bool enableDepthWrite        = !desc->disableDepthWrite;

    // Application des presets prédéfinis
    switch (desc->preset) {
        case MG_PIPE_PRESET_2D_SCREEN:
            cullMode         = VK_CULL_MODE_NONE;
            enableBlend      = false;
            enableDepthTest  = false;
            enableDepthWrite = false;
            break;

        case MG_PIPE_PRESET_2D_SPRITE:
            cullMode         = VK_CULL_MODE_NONE;
            enableBlend      = true;
            enableDepthTest  = false;
            enableDepthWrite = false;
            break;

        case MG_PIPE_PRESET_3D_OPAQUE:
            cullMode         = desc->cullMode ? desc->cullMode : VK_CULL_MODE_BACK_BIT;
            enableBlend      = false;
            enableDepthTest  = true;
            enableDepthWrite = true;
            break;

        case MG_PIPE_PRESET_3D_ALPHA:
            cullMode         = desc->cullMode ? desc->cullMode : VK_CULL_MODE_BACK_BIT;
            enableBlend      = true;
            enableDepthTest  = true;
            enableDepthWrite = false;
            break;

        case MG_PIPE_PRESET_WIREFRAME:
            polygonMode      = VK_POLYGON_MODE_LINE;
            cullMode         = VK_CULL_MODE_NONE;
            enableBlend      = false;
            enableDepthTest  = (desc->depthFormat != VK_FORMAT_UNDEFINED);
            enableDepthWrite = enableDepthTest;
            break;

        case MG_PIPE_PRESET_CUSTOM:
        default:
            break;
    }

    int stagecount=0;
    // 1. Shader Stages
    VkPipelineShaderStageCreateInfo stages[2] = {
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = desc->vertShader,
            .pName = "main"
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = desc->fragShader,
            .pName = "main"
        }
    };
    
    if(desc->vertShader)stagecount++;
    if(desc->fragShader)stagecount++;
    
    // 2. Vertex Input
    VkPipelineVertexInputStateCreateInfo vertexInput = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = desc->vertexBindingCount,
        .pVertexBindingDescriptions = desc->vertexBindings,
        .vertexAttributeDescriptionCount = desc->vertexAttributeCount,
        .pVertexAttributeDescriptions = desc->vertexAttributes
    };

    // 3. Input Assembly
    VkPipelineInputAssemblyStateCreateInfo inputAssembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = topology,
        .primitiveRestartEnable = VK_FALSE
    };

    // 4. Viewport & Scissor (Dynamiques)
    VkPipelineViewportStateCreateInfo viewportState = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1
    };

    // 5. Rasterizer
    VkPipelineRasterizationStateCreateInfo rasterizer = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .depthClampEnable = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = polygonMode,
        .cullMode = cullMode,           // <-- Utilise la variable calculée par le preset !
        .frontFace = frontFace,         // <-- Utilise desc->frontFace au lieu de forcer CCW !
        .depthBiasEnable = desc->shadowlike ? VK_TRUE : VK_FALSE,
        .depthBiasConstantFactor = desc->shadowlike ? 1.25f : 0.0f,
        .depthBiasSlopeFactor = desc->shadowlike ? 1.75f : 0.0f,
        .depthBiasClamp = 0.0f,
        .lineWidth = 1.0f
    };

    // 6. Multisampling
    VkPipelineMultisampleStateCreateInfo multisampling = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable = VK_FALSE
    };

    // 7. Depth & Stencil
    bool hasDepth = (desc->depthFormat != VK_FORMAT_UNDEFINED) && enableDepthTest;
    VkPipelineDepthStencilStateCreateInfo depthStencil = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = hasDepth ? VK_TRUE : VK_FALSE,
        .depthWriteEnable = (hasDepth && enableDepthWrite) ? VK_TRUE : VK_FALSE,
        .depthCompareOp = depthCompareOp,
        .depthBoundsTestEnable = VK_FALSE,
        .stencilTestEnable = VK_FALSE
    };

    // 8. Color Blending
    VkPipelineColorBlendAttachmentState colorBlendAttachment = {
        .blendEnable = enableBlend ? VK_TRUE : VK_FALSE,
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };

    bool hasColor = (desc->colorFormat != VK_FORMAT_UNDEFINED);
    VkPipelineColorBlendStateCreateInfo colorBlending = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .logicOpEnable = VK_FALSE,
        .attachmentCount = hasColor ? 1 : 0,
        .pAttachments = hasColor ? &colorBlendAttachment : NULL
    };

    // 9. Dynamic States
    VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkDynamicState dynamicStatesBias[] = {
    VK_DYNAMIC_STATE_VIEWPORT,
    VK_DYNAMIC_STATE_SCISSOR,
    VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, // Pour appeler vkCmdSetDepthBiasEnable
    VK_DYNAMIC_STATE_DEPTH_BIAS         // Pour appeler vkCmdSetDepthBias
    }; 
    VkPipelineDynamicStateCreateInfo dynamicState = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2,
        .pDynamicStates = dynamicStates
    };

    if( desc->shadowlike )
    {
        dynamicState.dynamicStateCount = 4;
        dynamicState.pDynamicStates = dynamicStatesBias;
    }
    // 10. Dynamic Rendering (Vulkan 1.3)
    VkPipelineRenderingCreateInfo renderingInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = hasColor ? 1 : 0,
        .pColorAttachmentFormats = hasColor ? &desc->colorFormat : NULL,
        .depthAttachmentFormat = desc->depthFormat
    };

    VkGraphicsPipelineCreateInfo pipelineInfo = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &renderingInfo,
        .stageCount = stagecount,
        .pStages = stages,
        .pVertexInputState = &vertexInput,
        .pInputAssemblyState = &inputAssembly,
        .pViewportState = &viewportState,
        .pRasterizationState = &rasterizer,
        .pMultisampleState = &multisampling,
        .pDepthStencilState = &depthStencil,
        .pColorBlendState = &colorBlending,
        .pDynamicState = &dynamicState,
        .layout = rawPipelineLayout
    };

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(device, desc->cache, 1, &pipelineInfo, NULL, &pipeline) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    return pipeline;
}

VkPipeline mg_compute_pipeline_create(
    VkDevice device,
    VkPipelineLayout pipelineLayout,
    VkShaderModule compShader,
    VkPipelineCache cache
) {
    if (!pipelineLayout || !compShader) return VK_NULL_HANDLE;

    VkComputePipelineCreateInfo computeInfo = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT,
            .module = compShader,
            .pName = "main"
        },
        .layout = pipelineLayout
    };

    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(device, cache, 1, &computeInfo, NULL, &pipeline) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return pipeline;
}






// 0. Booleans
bool hasDepth = true;
bool enableDepthTest = true;
bool enableDepthWrite = true;
bool enableBlend = false;
bool enableDepthBias = false;
bool hasColor = false;

// 1. Shader Stages
    VkPipelineShaderStageCreateInfo stages[2] = {
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = VK_NULL_HANDLE,
            .pName = "main"
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = VK_NULL_HANDLE,
            .pName = "main"
        }
    };
  
// 2. Vertex Input
    VkPipelineVertexInputStateCreateInfo vertexInput = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 0,
        .pVertexBindingDescriptions = NULL,
        .vertexAttributeDescriptionCount = 0,
        .pVertexAttributeDescriptions = NULL
    };

// 3. Input Assembly
    VkPipelineInputAssemblyStateCreateInfo inputAssembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .primitiveRestartEnable = VK_FALSE
    };

// 4. Viewport & Scissor (Dynamiques)
    VkPipelineViewportStateCreateInfo viewportState = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1
    };

// 5. Rasterizer
    VkPipelineRasterizationStateCreateInfo rasterizer = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .depthClampEnable = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,           // <-- Utilise la variable calculée par le preset !
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,         // <-- Utilise desc->frontFace au lieu de forcer CCW !
        .depthBiasEnable = VK_FALSE,
        .depthBiasConstantFactor = 0.0f,
        .depthBiasSlopeFactor = 0.0f,
        .depthBiasClamp = 0.0f,
        .lineWidth = 1.0f
    };
    
// 6. Multisampling
    VkPipelineMultisampleStateCreateInfo multisampling = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable = VK_FALSE
    };

// 7. Depth & Stencil
    VkPipelineDepthStencilStateCreateInfo depthStencil = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_FALSE,
        .depthWriteEnable = VK_FALSE,
        .depthCompareOp = VK_COMPARE_OP_LESS,
        .depthBoundsTestEnable = VK_FALSE,
        .stencilTestEnable = VK_FALSE
    };

// 8. Color Blending
    VkPipelineColorBlendAttachmentState colorBlendAttachment = {
        .blendEnable = VK_FALSE,
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };

    VkPipelineColorBlendStateCreateInfo colorBlending = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .logicOpEnable = VK_FALSE,
        .attachmentCount = 1,
        .pAttachments = &colorBlendAttachment
    };

// 9. Dynamic States
        VkDynamicState dynamicStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkDynamicState dynamicStatesBias[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, // Pour appeler vkCmdSetDepthBiasEnable
        VK_DYNAMIC_STATE_DEPTH_BIAS         // Pour appeler vkCmdSetDepthBias
        }; 
        VkPipelineDynamicStateCreateInfo dynamicState = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .dynamicStateCount = 2,
            .pDynamicStates = dynamicStates
        };

// 10. Dynamic Rendering (Vulkan 1.3)
    VkFormat color_static;
    VkPipelineRenderingCreateInfo renderingInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &color_static,
    };

VkGraphicsPipelineCreateInfo pipelineInfo = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &renderingInfo,
        .stageCount = 0,
        .pStages = stages,
        .pVertexInputState = &vertexInput,
        .pInputAssemblyState = &inputAssembly,
        .pViewportState = &viewportState,
        .pRasterizationState = &rasterizer,
        .pMultisampleState = &multisampling,
        .pDepthStencilState = &depthStencil,
        .pColorBlendState = &colorBlending,
        .pDynamicState = &dynamicState,
        .layout = VK_NULL_HANDLE
};



void mg_pipe_new(VkFormat color,VkFormat depth) {
    hasDepth = (depth != VK_FORMAT_UNDEFINED) && enableDepthTest;
        
    depthStencil.depthTestEnable = hasDepth ? VK_TRUE : VK_FALSE;
    depthStencil.depthWriteEnable = (hasDepth && enableDepthWrite) ? VK_TRUE : VK_FALSE,
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    colorBlendAttachment.blendEnable = enableBlend ? VK_TRUE : VK_FALSE;

    color_static = color;
    renderingInfo.depthAttachmentFormat = depth;

    if(enableDepthBias) {
        dynamicState.dynamicStateCount = 4;
        dynamicState.pDynamicStates = dynamicStatesBias;
    }

    bool hasColor = (color != VK_FORMAT_UNDEFINED);
    colorBlending.attachmentCount = hasColor ? 1 : 0;
    colorBlending.pAttachments = hasColor ? &colorBlendAttachment : NULL;
    renderingInfo.colorAttachmentCount = hasColor ? 1 : 0;
    renderingInfo.pColorAttachmentFormats = hasColor ? &color_static : NULL;
}

VkDevice mg_get_device(void);
VkPipelineCache cache = VK_NULL_HANDLE;


VkDescriptorSetLayoutBinding bindings0[8];
uint32_t n0 = 0;
VkDescriptorSetLayoutBinding bindings1[8];
uint32_t n1 = 0;
VkDescriptorSetLayoutBinding bindings2[8];
uint32_t n2 = 0;
VkDescriptorSetLayoutBinding bindings3[8];
uint32_t n3 = 0;

VkDescriptorSetLayout mg_descriptor_layout(uint32_t n) {
    return setLayouts[n];
}

VkDescriptorSetLayout mg_pipe_layout_io(uint32_t set) {
VkDescriptorSetLayoutBinding * pedit = NULL;
    uint32_t *pcounter = NULL;
    if(set==0){pedit = bindings0;pcounter = &n0;}
    if(set==1){pedit = bindings1;pcounter = &n1;}
    if(set==2){pedit = bindings2;pcounter = &n2;}
    if(set==3){pedit = bindings3;pcounter = &n3;}
    if(!(*pcounter))return VK_NULL_HANDLE;

    VkDescriptorSetLayoutCreateInfo setInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = (*pcounter),
        .pBindings = pedit
    };
    VkResult res = vkCreateDescriptorSetLayout(mg_get_device(), &setInfo, NULL, &setLayouts[rawsetCount]);
    //Il a bien été créé et tamponné
    flags[rawsetCount] |= MG_VALID_SETLAYOUT;
    return setLayouts[rawsetCount++];
}




VkPipelineLayout mg_pipe_layout(uint32_t pushConstantBytes,
                                VkShaderStageFlags pushStages){
   
    VkPushConstantRange pushRange = {
        .stageFlags = pushStages,
        .offset = 0,
        .size = pushConstantBytes
    };

    VkPipelineLayoutCreateInfo pipeLayoutInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = rawsetCount,
        .pSetLayouts = (rawsetCount > 0) ? setLayouts : NULL,
        .pushConstantRangeCount = (pushConstantBytes > 0) ? 1 : 0,
        .pPushConstantRanges = (pushConstantBytes > 0) ? &pushRange : NULL
    };

    if (vkCreatePipelineLayout(mg_get_device(), &pipeLayoutInfo, NULL, &layouts[next_layout]) != VK_SUCCESS)
    {
        return VK_NULL_HANDLE;
    }
    pipelineInfo.layout = layouts[next_layout];
    
    //Il a bien été créé et tamponné
    flags[next_layout] |= MG_VALID_LAYOUT;
    
    return layouts[next_layout++];
}


void mg_pipe_destroy_io(uint32_t set) {
    if(flags[set] & MG_VALID_SETLAYOUT && setLayouts[set])
    {    
        vkDestroyDescriptorSetLayout(mg_get_device(),setLayouts[set],NULL);
        flags[set]&=~MG_VALID_SETLAYOUT;
    }
}

void mg_pipe_destroy_layout(uint32_t set) {
    if(flags[set] & MG_VALID_LAYOUT && layouts[set])
    {    
        vkDestroyPipelineLayout(mg_get_device(),layouts[set],NULL);
        flags[set]&=~MG_VALID_LAYOUT;
    }
}

void mg_pipe_destroy(uint32_t set) {
    if(flags[set] & MG_VALID_PIPELINE && pipelines[set])
    {    
        vkDestroyPipeline(mg_get_device(),pipelines[set],NULL);
        flags[set]&=~MG_VALID_PIPELINE;
    }
}

void mg_pipe_free_io(VkDescriptorPool descriptorPool,uint32_t set) {
    if(flags[set] & MG_VALID_SET && sets[set])
    {    
        vkFreeDescriptorSets(mg_get_device(),descriptorPool,1,&sets[set]);
        flags[set]&=~MG_VALID_SET;
    }
}

VkPipelineLayout mg_layout(){return pipelineInfo.layout;}

#include <shaderc/shaderc.h>
VkShaderModule mg_shader_load(const char *path,shaderc_shader_kind kind);
VkPipeline mg_pipe_create_src(const char *vertsrc,const char *fragsrc)
{
    uint32_t count = 0;
    if(vertsrc)count++;
    if(fragsrc)count++;
    
    stages[0].module = vertsrc ? mg_shader_load(vertsrc, shaderc_vertex_shader) : VK_NULL_HANDLE;
    stages[1].module = fragsrc ? mg_shader_load(fragsrc, shaderc_fragment_shader) : VK_NULL_HANDLE; 
    pipelineInfo.stageCount = count;
    
    if (vkCreateGraphicsPipelines(mg_get_device(), cache, 1, &pipelineInfo, NULL, &pipelines[next_pipe]) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    if(vertsrc)vkDestroyShaderModule(mg_get_device(), stages[0].module, NULL);
    if(fragsrc)vkDestroyShaderModule(mg_get_device(), stages[1].module, NULL);
    
    //Il a bien été créé et tamponné
    flags[next_pipe] |= MG_VALID_PIPELINE;
    
    return pipelines[next_pipe++];
}

VkPipeline mg_pipe_create(VkShaderModule vert,VkShaderModule frag) {
    uint32_t count = 0;
    if(vert)count++;
    if(frag)count++;
    
    stages[0].module = vert;
    stages[1].module = frag;
    pipelineInfo.stageCount = count;
    
    if (vkCreateGraphicsPipelines(mg_get_device(), cache, 1, &pipelineInfo, NULL, &pipelines[next_pipe]) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    
    //Il a bien été créé et tamponné
    flags[next_pipe] |= MG_VALID_PIPELINE;
    return pipelines[next_pipe++];
}



void mg_pipe_decl_vertex(VkVertexInputBindingDescription* pvert,
                        VkVertexInputAttributeDescription* descs, 
                        uint32_t n ) {
    vertexInput.vertexBindingDescriptionCount = pvert ? 1 : 0;
    vertexInput.pVertexBindingDescriptions = pvert ? pvert : NULL;
    vertexInput.vertexAttributeDescriptionCount = n;
    vertexInput.pVertexAttributeDescriptions = descs;
}

void mg_pipe_cull(VkCullModeFlags flags) {
    rasterizer.cullMode = flags;
}

void mg_pipe_face(VkFrontFace face,VkBool32 shadowbias) {
    rasterizer.frontFace = face;
    rasterizer.depthBiasEnable = shadowbias ? VK_TRUE : VK_FALSE;
    rasterizer.depthBiasConstantFactor = shadowbias ? 1.25f : 0.0f;
    rasterizer.depthBiasSlopeFactor = shadowbias ? 1.75f : 0.0f;
    rasterizer.depthBiasClamp = 0.0f;
    if(shadowbias)
    {
        dynamicState.dynamicStateCount = 4;
        dynamicState.pDynamicStates = dynamicStatesBias;
    }
    else
    {
        dynamicState.dynamicStateCount = 2,
        dynamicState.pDynamicStates = dynamicStates;
    }
}

void mg_pipe_blend(VkBool32 doit) {
    colorBlendAttachment.blendEnable = doit;
    doit ? enableBlend = VK_TRUE : VK_FALSE;
}

void mg_pipe_depth_test(VkBool32 test,VkBool32 write) {
    depthStencil.depthTestEnable = test;
    depthStencil.depthWriteEnable = write;
    test ? enableDepthTest = VK_TRUE : VK_FALSE;
    write ? enableDepthWrite = VK_TRUE : VK_FALSE;
}

void mg_pipe_decl_io_clr(void) {
    n0=n1=n2=n3=0;
    rawsetCount = 0;
}

void mg_pipe_decl_io(uint32_t set, 
                    uint32_t bind,
                    VkDescriptorType type,VkShaderStageFlags flags) {
    VkDescriptorSetLayoutBinding * pedit = NULL;
    uint32_t *pcounter = NULL;
    if(set==0){pedit = bindings0;pcounter = &n0;}
    if(set==1){pedit = bindings1;pcounter = &n1;}
    if(set==2){pedit = bindings2;pcounter = &n2;}
    if(set==3){pedit = bindings3;pcounter = &n3;}
        pedit[bind].binding = bind;
        pedit[bind].descriptorCount = 1;
        pedit[bind].descriptorType = type;
        pedit[bind].stageFlags = flags;
    if(bind+1 > *(pcounter))*(pcounter)=bind+1;
}

VkDescriptorSet mg_pipe_set_ubo(uint32_t set,uint32_t binding,VkDescriptorPool descriptorPool,VkBuffer buffer,VkDeviceSize size) {
    
    VkDescriptorSetAllocateInfo allocInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptorPool,
        .descriptorSetCount = 1,
        .pSetLayouts = &setLayouts[set]
    };

    VkDescriptorSet cset = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(mg_get_device(), &allocInfo, &cset) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    VkDescriptorBufferInfo bufInfos = {
        .buffer = buffer,
        .offset = 0,
        .range = size
    };
    
    VkWriteDescriptorSet vkWrites = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = cset,
        .dstBinding = binding,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
        .pBufferInfo = &bufInfos
    };

    //Il a bien été créé et tamponné
    flags[next_set++] |= MG_VALID_SET;
    
    vkUpdateDescriptorSets(mg_get_device(), 1, &vkWrites, 0, NULL);
    return cset;
}