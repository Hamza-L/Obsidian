#include "o_log.h"

#include "renderer/backend/vulkan/o_b_renderer_internal_types.h"

#include "glslang_c_shader_types.h"
#include "glslang_c_interface.h"
#include "glslang/Public/resource_limits_c.h"

static bool glslang_ready = false;

bool shader_desc_is_valid(OShaderDesc desc) {
    if (!desc.data.binary != !desc.binarySize) {
        LOG_ERROR("shader binary pointer and size must be provided together\n");
        return false;
    }
    if (!desc.data.source != !desc.sourceSize) {
        LOG_ERROR("shader source pointer and size must be provided together\n");
        return false;
    }
    if (!desc.data.binary && !desc.data.source) {
        LOG_ERROR("no shader data provided. Cannot create shader\n");
        return false;
    }
    if (!desc.entry || !desc.entry[0]) {
        LOG_ERROR("no shader entry point provided. Cannot create shader\n");
        return false;
    }
    if (desc.data.binary && desc.data.source) {
        LOG_INFO("both binary and source shader data provided. using binary\n");
    }
    return true;
}

OShader renderer_shader_create(ORenderer *renderer, OShaderDesc desc) {
    (void)renderer;
    OShader shader = {0};
    if (!shader_desc_is_valid(desc)) return shader;

    if (!glslang_ready) {
        if (!glslang_initialize_process()) {
            LOG_ERROR("failed to initialize glslang");
            return shader;
        }
        glslang_ready = true;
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
