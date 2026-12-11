#include "mg_pipeline.h"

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

