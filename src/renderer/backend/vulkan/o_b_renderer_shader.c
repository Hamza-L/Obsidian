#include "o_log.h"

#include "o_memory.h"
#include "o_renderer.h"
#include "renderer/backend/vulkan/o_b_renderer_internal_types.h"

#include "glslang_c_shader_types.h"
#include "glslang_c_interface.h"
#include "glslang/Public/resource_limits_c.h"
#include "renderer/backend/vulkan/o_b_vulkan_loader.h"

#include <stdio.h>

static bool glslang_ready = false;

bool shader_desc_is_valid(OShaderDesc desc) {
    if (!desc.name) {
        LOG_INFO("no name provided for shader");
        return false;
    }
    if (!desc.data.binary != !desc.binarySize) {
        LOG_ERROR("shader binary pointer and size must be provided together");
        return false;
    }
    if (desc.data.binary && desc.data.binary[desc.binarySize] != '\0') {
        LOG_ERROR("shader binary must be null terminated");
        return false;
    }
    if (desc.data.source && desc.data.source[desc.sourceSize] != '\0') {
        LOG_ERROR("shader source must be null terminated");
        return false;
    }
    if (!desc.data.source != !desc.sourceSize) {
        LOG_ERROR("shader source pointer and size must be provided together");
        return false;
    }
    if (!desc.data.binary && !desc.data.source) {
        LOG_ERROR("no shader data provided. Cannot create shader");
        return false;
    }
    if (!desc.entry || !desc.entry[0]) {
        LOG_ERROR("no shader entry point provided. Cannot create shader");
        return false;
    }
    if (strlen(desc.entry) > MAX_SHADER_ENTRY_NAME_LEN) {
        LOG_ERROR("shader entry point length is too large (>%d)", MAX_SHADER_ENTRY_NAME_LEN);
        return false;
    }
    if (desc.data.binary && desc.data.source) {
        LOG_INFO("both binary and source shader data provided. using binary");
    }

    return true;
}

OShader renderer_shader_create(ORenderer *renderer, OShaderDesc desc) {
    OShader shader = {0};
    if (!shader_desc_is_valid(desc)) return shader;

    if (!(glslang_ready = glslang_initialize_process())) {
        LOG_ERROR("failed to initialize glslang");
        return shader;
    }

    if (desc.sourceSize && desc.data.source) {
        glslang_shader_t* glshader = NULL;
        glslang_program_t* program = NULL;
        glslang_stage_t stage = {0};

        switch (desc.stage) {
        case O_SHADER_VERTEX: stage = GLSLANG_STAGE_VERTEX; break;
        case O_SHADER_FRAGMENT: stage = GLSLANG_STAGE_FRAGMENT; break;
        case O_SHADER_COMPUTE: stage = GLSLANG_STAGE_COMPUTE; break;
        }

        glslang_input_t input = {
            .language = GLSLANG_SOURCE_GLSL,
            .client = GLSLANG_CLIENT_VULKAN,
            .client_version = GLSLANG_TARGET_VULKAN_1_2,
            .target_language = GLSLANG_TARGET_SPV,
            .target_language_version = GLSLANG_TARGET_SPV_1_5,
            .default_profile = GLSLANG_NO_PROFILE,
            .default_version = 450,
            .stage = stage,
            .code = (const char*)desc.data.source,
            .force_default_version_and_profile = false,
            .forward_compatible = false,
            .messages = GLSLANG_MSG_DEFAULT_BIT | GLSLANG_MSG_DEBUG_INFO_BIT,
            .resource = glslang_default_resource(),
        };

        glshader = glslang_shader_create(&input);
        if (!glshader) {
            goto cleanup;
        }
        glslang_shader_set_entry_point(glshader, desc.entry);

        if (!glslang_shader_preprocess(glshader, &input))	{
            fprintf(stderr,"GLSL preprocessing failed %s\n", desc.name);
            fprintf(stderr,"%s\n", glslang_shader_get_info_log(glshader));
            fprintf(stderr,"%s\n", glslang_shader_get_info_debug_log(glshader));
            fprintf(stderr,"%s\n", input.code);
            goto cleanup;
        }

        input.code = glslang_shader_get_preprocessed_code(glshader);
        if (!glslang_shader_parse(glshader, &input)) {
            fprintf(stderr,"GLSL preprocessing failed %s\n", desc.name);
            fprintf(stderr,"%s\n", glslang_shader_get_info_log(glshader));
            fprintf(stderr,"%s\n", glslang_shader_get_info_debug_log(glshader));
            fprintf(stderr,"%s\n", glslang_shader_get_preprocessed_code(glshader));
            goto cleanup;
        }

        program = glslang_program_create();
        if (!program) {
            goto cleanup;
        }
        glslang_program_add_shader(program, glshader);

        if (!glslang_program_link(program, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT)) {
            fprintf(stderr,"GLSL linking failed %s\n", desc.name);
            fprintf(stderr,"%s\n", glslang_program_get_info_log(program));
            fprintf(stderr,"%s\n", glslang_program_get_info_debug_log(program));
            goto cleanup;
        }

        glslang_spv_options_t options = {
            .generate_debug_info = RENDERER_VALIDATION ? true : false,
            .disable_optimizer = RENDERER_VALIDATION ? true : false,
            .optimize_size = RENDERER_VALIDATION ? false : true,
            .optimize_performance = RENDERER_VALIDATION ? false : true,
            .validate = RENDERER_VALIDATION ? true : false,
        };
        glslang_program_SPIRV_generate_with_options(program, stage, &options);

        size_t word_count = glslang_program_SPIRV_get_size(program);
        if (word_count == 0 || word_count > SIZE_MAX / sizeof(uint32_t)) {
            goto cleanup;
        }

        desc.binarySize = word_count * sizeof(uint32_t);
        desc.data.binary = malloc(desc.binarySize);
        if (!desc.data.binary) {
            goto cleanup;
        }
        glslang_program_SPIRV_get(program, (void*)desc.data.binary);

        const char* spirv_messages = glslang_program_SPIRV_get_messages(program);
        if (spirv_messages) LOG_INFO("(%s) %s\b", desc.name, spirv_messages);

    cleanup:
        if (glshader) glslang_shader_delete(glshader);
        if (program) glslang_program_delete(program);
    }

    if (desc.binarySize && desc.data.binary) {
        VkShaderModuleCreateInfo smci;
        memset(&smci, 0, sizeof(smci));
        smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        smci.codeSize = desc.binarySize;
        smci.pCode = (const uint32_t *)desc.data.binary;

        VkShaderModule module = VK_NULL_HANDLE;
        VkResult vr = vkCreateShaderModule(renderer->device, &smci, NULL, &module);
        if (vr == VK_SUCCESS && module != VK_NULL_HANDLE) {
            MHandle h = memory_pool_item_acquire(renderer->shaderPool);
            if (!HANDLE_IS_NULL(h)) {
                shader = *(OShader*)&h;
                OShaderSlot *shaderSlot = memory_pool_item_get(renderer->shaderPool, h);
                shaderSlot->module = module;
                shaderSlot->stage = desc.stage;
                uint32_t entryLen = strlen(desc.entry);
                memcpy(shaderSlot->entry, desc.entry, MAX_SHADER_ENTRY_NAME_LEN > entryLen ? entryLen : MAX_SHADER_ENTRY_NAME_LEN);
            }
        } else {
            LOG_ERROR("vkCreateShaderModule failed (vr=%d)", (int)vr);
        }
        free(desc.data.binary);
    }

    return shader;
}

void renderer_shader_update(ORenderer *renderer, OShader shader, OShaderDesc desc) {
    (void)renderer;
    (void)shader;
    (void)desc;
}

void renderer_shader_destroy(ORenderer *renderer, OShader shader) {
    (void)renderer;
    (void)shader;
}

void destroy_shadermodule_slot_callback(void *slot, void* userData) {
    OShaderSlot* shaderSlot = (OShaderSlot*)slot;
    ORenderer* renderer= (ORenderer*)userData;
    vkDestroyShaderModule(renderer->device, shaderSlot->module, NULL);
}

void renderer_shadermodule_destroy_all(ORenderer *renderer, MPool shaderPool) {
    memory_pool_for_each_item(shaderPool, destroy_shadermodule_slot_callback, renderer);
}
