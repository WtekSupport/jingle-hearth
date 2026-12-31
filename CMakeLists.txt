cmake_minimum_required(VERSION 3.20)
project(Fireplace LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static CRT (/MT) for self-contained single-file .scr
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SHADER_GEN_DIR "${CMAKE_BINARY_DIR}/generated_shaders")
file(MAKE_DIRECTORY "${SHADER_GEN_DIR}")

find_program(FXC_EXECUTABLE fxc HINTS
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64"
)

if(NOT FXC_EXECUTABLE)
    message(FATAL_ERROR "fxc.exe not found. Please install Windows 10/11 SDK.")
endif()

add_executable(pack_shaders tools/pack_shaders.cpp)
target_compile_definitions(pack_shaders PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(pack_shaders PRIVATE cabinet)

set(SHADER_CSOS "")
set(PACK_ARGS "")

function(compile_shader FILE ENTRY PROFILE VAR_NAME)
    set(OUT_CSO "${SHADER_GEN_DIR}/${VAR_NAME}.cso")
    add_custom_command(
        OUTPUT "${OUT_CSO}"
        COMMAND "${FXC_EXECUTABLE}" /T ${PROFILE} /E ${ENTRY} /O2 /Qstrip_reflect /Qstrip_debug /Qstrip_priv /nologo /I "${CMAKE_SOURCE_DIR}/shaders" /Fo "${OUT_CSO}" "${CMAKE_SOURCE_DIR}/shaders/${FILE}"
        DEPENDS "${CMAKE_SOURCE_DIR}/shaders/${FILE}" "${CMAKE_SOURCE_DIR}/shaders/common.hlsli"
        COMMENT "Compiling shader ${FILE}:${ENTRY} (${PROFILE})"
    )
    list(APPEND SHADER_CSOS "${OUT_CSO}")
    list(APPEND PACK_ARGS "${VAR_NAME}=${OUT_CSO}")
    set(SHADER_CSOS "${SHADER_CSOS}" PARENT_SCOPE)
    set(PACK_ARGS "${PACK_ARGS}" PARENT_SCOPE)
endfunction()

compile_shader(fire_sim.hlsl    CSInject         cs_5_0 cs_inject)
compile_shader(fire_sim.hlsl    CSVorticity      cs_5_0 cs_vorticity)
compile_shader(fire_sim.hlsl    CSAdvectVel      cs_5_0 cs_advect_vel)
compile_shader(fire_sim.hlsl    CSAdvectScalars  cs_5_0 cs_advect_scalars)
compile_shader(fire_sim.hlsl    CSDivergence     cs_5_0 cs_divergence)
compile_shader(fire_sim.hlsl    CSJacobi         cs_5_0 cs_jacobi)
compile_shader(fire_sim.hlsl    CSProject        cs_5_0 cs_project)
compile_shader(fire_sim.hlsl    CSSparks         cs_5_0 cs_sparks)

compile_shader(scene.hlsl       VSFullscreen     vs_5_0 vs_fullscreen)
compile_shader(scene.hlsl       PSScene          ps_5_0 ps_scene)
compile_shader(scene.hlsl       PSBrickGlow      ps_5_0 ps_brick_glow)

compile_shader(fire_render.hlsl PSFireRaymarch   ps_5_0 ps_fire_raymarch)
compile_shader(fire_render.hlsl VSSparks         vs_5_0 vs_sparks)
compile_shader(fire_render.hlsl PSSparks         ps_5_0 ps_sparks)

compile_shader(globes.hlsl      VSGlobes         vs_5_0 vs_globes)
compile_shader(globes.hlsl      PSGlobes         ps_5_0 ps_globes)

compile_shader(post.hlsl        PSBloomThreshold ps_5_0 ps_bloom_threshold)
compile_shader(post.hlsl        PSBloomBlurH     ps_5_0 ps_bloom_blur_h)
compile_shader(post.hlsl        PSBloomBlurV     ps_5_0 ps_bloom_blur_v)
compile_shader(post.hlsl        PSComposite      ps_5_0 ps_composite)

set(SHADER_PACK_H "${SHADER_GEN_DIR}/shaders_pack.h")
add_custom_command(
    OUTPUT "${SHADER_PACK_H}"
    COMMAND $<TARGET_FILE:pack_shaders> "${SHADER_PACK_H}" ${PACK_ARGS}
    DEPENDS pack_shaders ${SHADER_CSOS}
    COMMENT "Compressing all 18 shaders with LZMS"
)

add_executable(Fireplace WIN32
    src/main.cpp
    src/settings.cpp
    src/audio.cpp
    src/renderer.cpp
    src/resource.rc
    "${SHADER_PACK_H}"
)

target_include_directories(Fireplace PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${SHADER_GEN_DIR}"
)

target_compile_definitions(Fireplace PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(Fireplace PRIVATE /utf-8 /W3 /O1 /Os /GL /Gy /Gw)
target_link_options(Fireplace PRIVATE /LTCG /OPT:REF /OPT:ICF)
set_target_properties(Fireplace PROPERTIES
    OUTPUT_NAME "Fireplace"
    SUFFIX ".scr"
)

target_link_libraries(Fireplace PRIVATE
    cabinet
    d3d11
    dxgi
    ole32
    avrt
    comctl32
    advapi32
    user32
    gdi32
    shell32
    winmm
)
