cmake_minimum_required(VERSION 3.22)
project(smart2k_render C)

# Embed shaders from native/render/shaders/ directly into a generated header at build time
# so libsmart2k_render.so is self-contained with zero runtime dependency on external files.
set(SHADER_GEN_H "${CMAKE_CURRENT_BINARY_DIR}/render_shaders_embedded.h")

function(embed_shader OUT_VAR FILE_PATH VAR_NAME)
    file(READ "${FILE_PATH}" SHADER_RAW)
    string(REPLACE "\\" "\\\\" SHADER_ESC "${SHADER_RAW}")
    string(REPLACE "\"" "\\\"" SHADER_ESC "${SHADER_ESC}")
    string(REPLACE "\n" "\\n\"\n\"" SHADER_ESC "${SHADER_ESC}")
    set(${OUT_VAR} "static const char *${VAR_NAME} =\n\"${SHADER_ESC}\";\n\n" PARENT_SCOPE)
endfunction()

embed_shader(S_VERT "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fullscreen.vert" "kS2KVertexShader")
embed_shader(S_YUV  "${CMAKE_CURRENT_SOURCE_DIR}/shaders/yuv_to_rgb.frag" "kS2KYuvToRgbFrag")
embed_shader(S_DOWN "${CMAKE_CURRENT_SOURCE_DIR}/shaders/downscale_bicubic.frag" "kS2KDownscaleBicubicFrag")
embed_shader(S_HDR  "${CMAKE_CURRENT_SOURCE_DIR}/shaders/hdr10_tonemap.frag" "kS2KHdrTonemapFrag")
embed_shader(S_OES  "${CMAKE_CURRENT_SOURCE_DIR}/shaders/oes_external.frag" "kS2KOesExternalFrag")

file(WRITE "${SHADER_GEN_H}"
    "#ifndef SMART2K_RENDER_SHADERS_EMBEDDED_H\n"
    "#define SMART2K_RENDER_SHADERS_EMBEDDED_H\n\n"
    "${S_VERT}${S_YUV}${S_DOWN}${S_HDR}${S_OES}"
    "#endif\n"
)

add_library(smart2k_render SHARED render_engine.c)

set_target_properties(smart2k_render PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_VISIBILITY_PRESET hidden
    OUTPUT_NAME "smart2k_render"
)

target_include_directories(smart2k_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_compile_options(smart2k_render PRIVATE -Wall -Wextra -Werror -O2 -fPIC)

if(ANDROID)
    target_link_options(smart2k_render PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
    target_link_libraries(smart2k_render PRIVATE GLESv3 EGL log)
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(smart2k_render PRIVATE OpenGL::GLES3 OpenGL::EGL)
endif()
