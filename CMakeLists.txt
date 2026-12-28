cmake_minimum_required(VERSION 3.10)
project(SEPA VERSION 0.1.0)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR})
set(TESTFILE_DIRECTORY ${PROJECT_SOURCE_DIR}/arch)

#==============================================================================
# VULKAN
#

find_package(Vulkan REQUIRED)
message(STATUS "Vulkan found in: ${SHADERC_LIB}")

set(VULKAN_INCLUDE_DIR  Z:/VulkanSDK/1.4.363.1/Include)
set(VULKAN_LIB_DIR      Z:/VulkanSDK/1.4.363.1/Lib)  

#==============================================================================
# IMGUI
#
set(IMGUI_DIR ${PROJECT_SOURCE_DIR}/deps/imgui)

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
)

target_include_directories(imgui PUBLIC 
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${VULKAN_INCLUDE_DIR}
)

#==============================================================================
# SEPA
#

add_executable(${PROJECT_NAME} 
    main.c 
    mg_window.c 
    mg_vulkan.c 
    mg_gpu_heap.c 
    mg_frame_ring.c 
    mg_layout.c 
    mg_pipeline.c
    mg_material.c
    mg_mesh.c
    mg_gui.cpp
    mg_voxel3d.c
    mg_audio.c
    mg_soundandmusic.c
)

target_include_directories(${PROJECT_NAME} PRIVATE
    "Z:/msys64/ucrt64/include"
    ${VULKAN_INCLUDE_DIR}
)
target_link_directories(${PROJECT_NAME} PRIVATE "Z:/msys64/ucrt64/lib")

target_link_libraries(${PROJECT_NAME} PRIVATE
    imgui
    vulkan-1
    shaderc_shared
    dwmapi
)
target_link_options(${PROJECT_NAME} PRIVATE -fuse-ld=lld)

#==============================================================================
# KTX (Khronos Texture) 4.3.2
#

include(FetchContent)

# On désactive tout ce qui est inutile pour votre moteur (CLI, tests, docs)
set(KTX_FEATURE_TOOLS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_TESTS OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_DOC OFF CACHE BOOL "" FORCE)
set(KTX_FEATURE_VULKAN ON CACHE BOOL "" FORCE)
set(KTX_FEATURE_GL_UPLOAD OFF CACHE BOOL "" FORCE) # Désactive OpenGL si vous n'utilisez que Vulkan
set(KTX_FEATURE_STATIC_LIBRARY ON CACHE BOOL "" FORCE)

FetchContent_Declare(
    ktx
    GIT_REPOSITORY https://github.com/KhronosGroup/KTX-Software.git
    GIT_TAG v4.3.2 # ou la dernière release stable
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(ktx)

# Lien avec votre exécutable
target_link_libraries(${PROJECT_NAME} PRIVATE ktx)
target_compile_definitions(${PROJECT_NAME} PRIVATE KHRONOS_STATIC)

# ==============================================================================
# stb_image (chargement PNG, JPG, TGA, BMP...)
# ==============================================================================
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(stb)

# Ajoute simplement le dossier téléchargé aux includes de ton exécutable
target_include_directories(${PROJECT_NAME} PRIVATE ${stb_SOURCE_DIR})

# ==============================================================================
# MiniAudio
# ==============================================================================
FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(miniaudio)

# Ajoute simplement le dossier téléchargé aux includes de ton exécutable
target_include_directories(${PROJECT_NAME} PRIVATE 
                            ${miniaudio_SOURCE_DIR}
                            ${miniaudio_SOURCE_DIR}/extras/decoders/stb_vorbis)

#==============================================================================
# SHADERS SPIR-V (GLSL -> .spv)
#==============================================================================

# 1. Recherche explicite de glslangValidator (via variable d'env VULKAN_SDK en priorité)
find_program(GLSLANG_VALIDATOR 
    NAMES glslangValidator 
    HINTS "$ENV{VULKAN_SDK}/Bin" "Z:/VulkanSDK/1.4.363.1/Bin"
    REQUIRED
)

# Récupère automatiquement tous les shaders du dossier (et sous-dossiers si besoin)
file(GLOB SHADER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.comp"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.geom"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.tesc"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.tese"
)

set(SPIRV_OUTPUTS "")

foreach(SHADER_FILE IN LISTS SHADER_SOURCES)
    get_filename_component(FILE_NAME "${SHADER_FILE}" NAME)
    
    # Génère dans le dossier de build (et non dans les sources)
    set(SPV_FILE "${CMAKE_CURRENT_BINARY_DIR}/shaders/${FILE_NAME}.spv")

    add_custom_command(
        OUTPUT "${SPV_FILE}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        COMMAND "${GLSLANG_VALIDATOR}" -V "${SHADER_FILE}" -o "${SPV_FILE}"
        DEPENDS "${SHADER_FILE}"
        COMMENT "Compilation du shader ${FILE_NAME} en SPIR-V..."
        VERBATIM
    )
    list(APPEND SPIRV_OUTPUTS "${SPV_FILE}")
endforeach()

# Cible liée à l'exécutable principal
add_custom_target(build_shaders DEPENDS ${SPIRV_OUTPUTS})
add_dependencies(${PROJECT_NAME} build_shaders)

# Copie automatique des .spv à côté de SEPA.exe après compilation (compatible Multi-Config MSVC)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders"
    COMMENT "Copie dans le dossier shaders/"
)

#==============================================================================
# VASM (Flat Assembler) et VASM (Vulkan Assembler) pour assembler les fichiers de test .asm et .s
#

# 1. Configuration de vasm (Attention au Z:/ et au .exe)
set(VASM_EXECUTABLE "Z:/2026/Code/vbcc_win_x64/vbcc/bin/vasm6502_oldstyle.exe")
set(VASM_FLAGS -Fbin -dotdir)

set(VASM_SOURCES
    ${TESTFILE_DIRECTORY}/system.s
)
set(VASM_OBJECTS "")

# 3. Règle de compilation pour chaque fichier .s (Noms de variables harmonisés)
# 2. Générer directement test_6502.bin dans la boucle foreach :
foreach(ASM_FILE ${VASM_SOURCES})
    get_filename_component(FILE_NAME ${ASM_FILE} NAME_WE)
    set(OBJ_FILE "${CMAKE_CURRENT_SOURCE_DIR}/${FILE_NAME}.bin")

    add_custom_command(
        OUTPUT ${OBJ_FILE}
        COMMAND ${VASM_EXECUTABLE} ${VASM_FLAGS} -o ${OBJ_FILE} ${ASM_FILE}
        DEPENDS ${ASM_FILE}
        COMMENT "Assemblage de ${FILE_NAME}.s avec vasm"
    )
    list(APPEND VASM_OBJECTS ${OBJ_FILE})
endforeach()

#4. Création de la cible finale (ex: édition de liens avec vlink)
set(VLINK_EXECUTABLE "Z:/2026/Code/vbcc_win_x64/vbcc/bin/vlink.exe")
set(TARGET_BIN "${TESTFILE_DIRECTORY}/system.bin")
# 3. Faire dépendre build_vasm de ${VASM_OBJECTS} (puisque vlink est commenté) :
add_custom_target(build_vasm ALL DEPENDS ${VASM_OBJECTS})

#add_custom_command(
#    OUTPUT ${TARGET_BIN}
#    COMMAND ${VLINK_EXECUTABLE} -bamigahunk -o ${TARGET_BIN} ${VASM_OBJECTS}
#    DEPENDS ${VASM_OBJECTS}
#    COMMENT "Édition de liens avec vlink"
#)

# CIBLE OBLIGATOIRE pour que CMake lance vasm et vlink au Build !

#==============================================================================
# FASM (Flat Assembler) et VASM (Vulkan Assembler) pour assembler les fichiers de test .asm et .s
#

# 2. Recherche de fasm.exe dans le PATH (ou précise le dossier dans HINTS)
    find_program(FASM_EXECUTABLE NAMES fasm fasm.exe HINTS "Z:2026/Code/fasmw17335")

if(FASM_EXECUTABLE)
    set(ASM_SRC "${TESTFILE_DIRECTORY}/test_app.asm")
    set(OBJ_OUT "${TESTFILE_DIRECTORY}/test_app.exe")

    # Commande qui appelle fasm dès que test_opcodes.asm est modifié
    add_custom_command(
        OUTPUT "${OBJ_OUT}"
        COMMAND "${FASM_EXECUTABLE}" "${ASM_SRC}" "${OBJ_OUT}"
        DEPENDS "${ASM_SRC}"
        COMMENT "Assemblage de test_opcodes.asm avec FASM..."
    )

    # Cible automatique intégrée au build global (ALL)
    add_custom_target(build_tests ALL DEPENDS "${OBJ_OUT}")
else()
    message(WARNING "FASM introuvable : les fichiers de test .asm ne seront pas assemblés.")
endif()