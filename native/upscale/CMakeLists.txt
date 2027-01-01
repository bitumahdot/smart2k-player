cmake_minimum_required(VERSION 3.22)
project(smart2k_upscale CXX)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(ANIME4K_UPSTREAM_GLSL "${CMAKE_CURRENT_SOURCE_DIR}/anime4k/upstream/glsl")
set(ANIME4K_EMBED_H "${CMAKE_CURRENT_BINARY_DIR}/anime4k_shaders_embedded.h")
set(CAS_EMBED_H "${CMAKE_CURRENT_BINARY_DIR}/cas_shader_embedded.h")

set(ANIME4K_CURATED_FILES
    "${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Clamp_Highlights.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Restore_CNN_M.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Restore_CNN_S.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_Upscale_CNN_x2_M.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_Upscale_CNN_x2_S.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_AutoDownscalePre_x2.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_AutoDownscalePre_x4.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl"
    "${ANIME4K_UPSTREAM_GLSL}/Denoise/Anime4K_Denoise_Bilateral_Mean.glsl"
)

add_custom_command(
    OUTPUT "${ANIME4K_EMBED_H}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_shaders.py"
        "${ANIME4K_EMBED_H}" "SMART2K_ANIME4K_SHADERS_EMBEDDED_H"
        "kA4K_Clamp_Highlights=${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Clamp_Highlights.glsl"
        "kA4K_Restore_CNN_M=${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Restore_CNN_M.glsl"
        "kA4K_Restore_CNN_S=${ANIME4K_UPSTREAM_GLSL}/Restore/Anime4K_Restore_CNN_S.glsl"
        "kA4K_Upscale_CNN_x2_M=${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_Upscale_CNN_x2_M.glsl"
        "kA4K_Upscale_CNN_x2_S=${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_Upscale_CNN_x2_S.glsl"
        "kA4K_AutoDownscalePre_x2=${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_AutoDownscalePre_x2.glsl"
        "kA4K_AutoDownscalePre_x4=${ANIME4K_UPSTREAM_GLSL}/Upscale/Anime4K_AutoDownscalePre_x4.glsl"
        "kA4K_Upscale_Denoise_CNN_x2_M=${ANIME4K_UPSTREAM_GLSL}/Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl"
        "kA4K_Denoise_Bilateral_Mean=${ANIME4K_UPSTREAM_GLSL}/Denoise/Anime4K_Denoise_Bilateral_Mean.glsl"
    DEPENDS ${ANIME4K_CURATED_FILES} "${CMAKE_CURRENT_SOURCE_DIR}/embed_shaders.py"
    VERBATIM
)

add_custom_command(
    OUTPUT "${CAS_EMBED_H}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_shaders.py"
        "${CAS_EMBED_H}" "SMART2K_CAS_SHADER_EMBEDDED_H"
        "kS2KCasFragShader=${CMAKE_CURRENT_SOURCE_DIR}/cas/ffx_cas_gles.frag"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cas/ffx_cas_gles.frag" "${CMAKE_CURRENT_SOURCE_DIR}/embed_shaders.py"
    VERBATIM
)

set(LITERT_HEADERS_DIR "" CACHE PATH "Path containing extracted LiteRT/TFLite C headers")

add_library(smart2k_upscale SHARED
    upscale_engine.cpp
    anime4k/anime4k_pipeline.cpp
    cas/cas_engine.cpp
    tflite/tflite_engine.cpp
    "${ANIME4K_EMBED_H}"
    "${CAS_EMBED_H}"
)

set_target_properties(smart2k_upscale PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    OUTPUT_NAME "smart2k_upscale"
)

target_compile_definitions(smart2k_upscale PRIVATE SMART2K_HAS_EMBEDDED_ANIME4K=1)
target_include_directories(smart2k_upscale PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

if(LITERT_HEADERS_DIR AND EXISTS "${LITERT_HEADERS_DIR}/tflite/c/c_api.h")
    message(STATUS "Using real LiteRT/TFLite headers from ${LITERT_HEADERS_DIR}")
    target_include_directories(smart2k_upscale PRIVATE "${LITERT_HEADERS_DIR}")
    target_compile_definitions(smart2k_upscale PRIVATE SMART2K_HAS_LITERT_HEADERS=1)
endif()

target_compile_options(smart2k_upscale PRIVATE -Wall -Wextra -Werror -O2 -fPIC)

if(ANDROID)
    target_link_options(smart2k_upscale PRIVATE -Wl,-z,max-page-size=16384 -Wl,--no-undefined)
    target_link_libraries(smart2k_upscale PRIVATE GLESv3 EGL log dl)
else()
    target_compile_definitions(smart2k_upscale PRIVATE SMART2K_ENABLE_GLES=1)
    find_package(OpenGL REQUIRED)
    target_link_libraries(smart2k_upscale PRIVATE OpenGL::GLES3 ${CMAKE_DL_LIBS})
endif()
