cmake_minimum_required(VERSION 3.20)
project(VoxelEngine LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

if(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
    set(VOXEL_USER_HOME "$ENV{HOME}")
elseif(WIN32 AND DEFINED ENV{USERPROFILE} AND NOT "$ENV{USERPROFILE}" STREQUAL "")
    set(VOXEL_USER_HOME "$ENV{USERPROFILE}")
else()
    set(VOXEL_USER_HOME "")
endif()

set(VOXEL_LIBRARIES_ROOT "${VOXEL_USER_HOME}/Libraries" CACHE PATH "Base folder containing third-party libraries")

find_package(OpenGL REQUIRED)

set(SDL3_ROOT "${VOXEL_LIBRARIES_ROOT}/SDL" CACHE PATH "Path to an SDL3 installation or source tree")
find_package(SDL3 CONFIG QUIET)

if(NOT TARGET SDL3::SDL3)
    set(SDL3_LINK_TARGET "")
    set(SDL3_SOURCE_ROOT "${SDL3_ROOT}")

    if(NOT (EXISTS "${SDL3_SOURCE_ROOT}/CMakeLists.txt" AND EXISTS "${SDL3_SOURCE_ROOT}/include/SDL3/SDL.h"))
        file(GLOB SDL3_CHILD_CANDIDATES LIST_DIRECTORIES true "${SDL3_ROOT}/SDL3*")
        foreach(SDL3_CHILD_DIR IN LISTS SDL3_CHILD_CANDIDATES)
            if(EXISTS "${SDL3_CHILD_DIR}/CMakeLists.txt" AND EXISTS "${SDL3_CHILD_DIR}/include/SDL3/SDL.h")
                set(SDL3_SOURCE_ROOT "${SDL3_CHILD_DIR}")
                break()
            endif()
        endforeach()
    endif()

    if(EXISTS "${SDL3_SOURCE_ROOT}/CMakeLists.txt" AND EXISTS "${SDL3_SOURCE_ROOT}/include/SDL3/SDL.h")
        add_subdirectory("${SDL3_SOURCE_ROOT}" "${CMAKE_BINARY_DIR}/_deps/sdl3-build")

        if(TARGET SDL3::SDL3)
            set(SDL3_LINK_TARGET SDL3::SDL3)
        elseif(TARGET SDL3-shared)
            set(SDL3_LINK_TARGET SDL3-shared)
        elseif(TARGET SDL3-static)
            set(SDL3_LINK_TARGET SDL3-static)
        endif()
    endif()

    if(NOT SDL3_LINK_TARGET)
        set(SDL_SHARED ON CACHE BOOL "Build the SDL3 shared library" FORCE)
        set(SDL_STATIC OFF CACHE BOOL "Build the SDL3 static library" FORCE)
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "Build the SDL3 test library" FORCE)
        set(SDL_TESTS OFF CACHE BOOL "Build the SDL3 tests" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "Build the SDL3 examples" FORCE)

        FetchContent_Declare(
            SDL3
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG 4efb4a0d95e8187a77f2574d197e6843e483c5bf
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(SDL3)

        if(TARGET SDL3::SDL3)
            set(SDL3_LINK_TARGET SDL3::SDL3)
        elseif(TARGET SDL3-shared)
            set(SDL3_LINK_TARGET SDL3-shared)
        else()
            message(FATAL_ERROR "SDL3 was downloaded but did not provide a supported CMake target.")
        endif()
    endif()
else()
    set(SDL3_LINK_TARGET SDL3::SDL3)
endif()

set(SDL3_RUNTIME_TARGET "")
foreach(SDL3_TARGET_CANDIDATE SDL3-shared SDL3::SDL3-shared "${SDL3_LINK_TARGET}")
    if(TARGET "${SDL3_TARGET_CANDIDATE}")
        get_target_property(SDL3_ALIASED_TARGET "${SDL3_TARGET_CANDIDATE}" ALIASED_TARGET)
        if(SDL3_ALIASED_TARGET)
            set(SDL3_ACTUAL_TARGET "${SDL3_ALIASED_TARGET}")
        else()
            set(SDL3_ACTUAL_TARGET "${SDL3_TARGET_CANDIDATE}")
        endif()

        get_target_property(SDL3_TARGET_TYPE "${SDL3_ACTUAL_TARGET}" TYPE)
        if(SDL3_TARGET_TYPE STREQUAL "SHARED_LIBRARY" OR SDL3_TARGET_TYPE STREQUAL "MODULE_LIBRARY")
            set(SDL3_RUNTIME_TARGET "${SDL3_ACTUAL_TARGET}")
            break()
        endif()
    endif()
endforeach()

set(GLM_ROOT "${VOXEL_LIBRARIES_ROOT}/glm-1.0.3" CACHE PATH "Path to glm root folder")
if(NOT EXISTS "${GLM_ROOT}/glm/glm.hpp")
    FetchContent_Declare(
        glm
        GIT_REPOSITORY https://github.com/g-truc/glm.git
        GIT_TAG 8d1fd52e5ab5590e2c81768ace50c72bae28f2ed
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(glm)
    set(GLM_ROOT "${glm_SOURCE_DIR}")
endif()

set(STB_ROOT "${VOXEL_LIBRARIES_ROOT}/stb_image" CACHE PATH "Path to stb root folder")
if(NOT EXISTS "${STB_ROOT}/stb_image.h")
    FetchContent_Declare(
        stb
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(stb)
    set(STB_ROOT "${stb_SOURCE_DIR}")
endif()

add_executable(VoxelEngine
    main.cpp
    src/AtlasTexture.cpp
    src/BlockAnimation.cpp
    src/BlockModelLoader.cpp
    src/BlockLighting.cpp
    src/Camera.cpp
    src/Chunk.cpp
    src/CubeMesh.cpp
    src/DataFormat.cpp
    src/DataSchema.cpp
    src/DebugCLI.cpp
    src/DebugOverlay.cpp
    src/FileDialog.cpp
    src/Grid.cpp
    src/HandModel.cpp
    src/Hotbar.cpp
    src/JSON.cpp
    src/Lighting.cpp
    src/LightingRenderer.cpp
    src/Skylight.cpp
    src/AnimationHandler.cpp
    src/FluidGrid.cpp
    src/MenuSession.cpp
    src/Physics.cpp
    src/CapeModel.cpp
    src/PlayerModel.cpp
    src/Shader.cpp
    src/SkinTexture.cpp
    src/StructureFile.cpp
    src/TerrainGen.cpp
    src/TransparentRenderQueue.cpp
    src/WorldFile.cpp
    src/WorldSession.cpp
)

if(NOT EXISTS "${GLM_ROOT}/glm/glm.hpp")
    message(FATAL_ERROR "glm not found at '${GLM_ROOT}'. Expected ${GLM_ROOT}/glm/glm.hpp")
endif()

if(NOT EXISTS "${STB_ROOT}/stb_image.h")
    message(FATAL_ERROR "stb_image.h not found at '${STB_ROOT}'.")
endif()

FetchContent_Declare(
    imgui_src
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.7.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(imgui_src)

FetchContent_Declare(
    tinygltf
    GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
    GIT_TAG v2.9.0
    SOURCE_SUBDIR cmake-no-add-subdirectory
)
FetchContent_MakeAvailable(tinygltf)

set(IMGUI_REQUIRED_SOURCES
    "${imgui_src_SOURCE_DIR}/imgui.cpp"
    "${imgui_src_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_src_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_src_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_src_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_src_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp"
)

foreach(IMGUI_SOURCE IN LISTS IMGUI_REQUIRED_SOURCES)
    if(NOT EXISTS "${IMGUI_SOURCE}")
        message(FATAL_ERROR "Missing Dear ImGui source file: ${IMGUI_SOURCE}")
    endif()
endforeach()

add_library(imgui STATIC
    ${IMGUI_REQUIRED_SOURCES}
)

target_include_directories(imgui PUBLIC
    "${imgui_src_SOURCE_DIR}"
    "${imgui_src_SOURCE_DIR}/backends"
)

target_link_libraries(imgui PUBLIC
    ${SDL3_LINK_TARGET}
    OpenGL::GL
)

target_include_directories(VoxelEngine PRIVATE
    include
    ${GLM_ROOT}
    ${STB_ROOT}
    ${tinygltf_SOURCE_DIR}
)

target_link_libraries(VoxelEngine PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
target_link_libraries(VoxelEngine PRIVATE imgui)

option(VOXEL_BUILD_DATA_TESTS "Build data format and schema tests" OFF)
if(VOXEL_BUILD_DATA_TESTS)
    enable_testing()
    add_executable(DataFormatSchemaTests
        tests/DataFormatSchemaTests.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
    )
    target_include_directories(DataFormatSchemaTests PRIVATE include)
    add_test(NAME data_schema COMMAND DataFormatSchemaTests)
    set_tests_properties(data_schema PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

option(VOXEL_BUILD_FLUID_TESTS "Build focused fluid simulation and rendering tests" OFF)
if(VOXEL_BUILD_FLUID_TESTS)
    enable_testing()
    add_executable(FluidGridTests
        tests/FluidGridTests.cpp
        src/FluidGrid.cpp
        src/AtlasTexture.cpp
        src/Shader.cpp
        src/TransparentRenderQueue.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
    )
    target_include_directories(FluidGridTests PRIVATE include ${GLM_ROOT} ${STB_ROOT})
    target_link_libraries(FluidGridTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME fluid_simulation COMMAND FluidGridTests)
    add_test(NAME fluid_rendering COMMAND FluidGridTests --render)
    set_tests_properties(fluid_simulation fluid_rendering PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

option(VOXEL_BUILD_BLOCK_TESTS "Build focused block update tests" OFF)
if(VOXEL_BUILD_BLOCK_TESTS)
    enable_testing()
    add_executable(BlockUpdateTests
        tests/BlockUpdateTests.cpp
        src/BlockAnimation.cpp
        src/AtlasTexture.cpp
        src/BlockModelLoader.cpp
        src/Camera.cpp
        src/Chunk.cpp
        src/CubeMesh.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/FluidGrid.cpp
        src/Grid.cpp
        src/HandModel.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Skylight.cpp
        src/Physics.cpp
        src/Shader.cpp
        src/SkinTexture.cpp
        src/StructureFile.cpp
        src/TerrainGen.cpp
        src/TransparentRenderQueue.cpp
        src/WorldFile.cpp
    )
    target_include_directories(BlockUpdateTests PRIVATE include ${GLM_ROOT} ${STB_ROOT} ${tinygltf_SOURCE_DIR})
    target_link_libraries(BlockUpdateTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME block_updates COMMAND BlockUpdateTests)
    add_test(NAME block_rendering COMMAND BlockUpdateTests --render)
    set_tests_properties(block_updates block_rendering PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

option(VOXEL_BUILD_TRANSLUCENCY_TESTS "Build translucent rendering tests" OFF)
if(VOXEL_BUILD_TRANSLUCENCY_TESTS)
    enable_testing()
    add_executable(TranslucencyTests
        tests/TranslucencyTests.cpp
        src/BlockAnimation.cpp
        src/AtlasTexture.cpp
        src/Camera.cpp
        src/Chunk.cpp
        src/CubeMesh.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/FluidGrid.cpp
        src/Grid.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Skylight.cpp
        src/Shader.cpp
        src/TransparentRenderQueue.cpp
    )
    target_include_directories(TranslucencyTests PRIVATE include ${GLM_ROOT} ${STB_ROOT})
    target_link_libraries(TranslucencyTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME translucency_rendering COMMAND TranslucencyTests)
    set_tests_properties(translucency_rendering PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

option(VOXEL_BUILD_LIGHTING_TESTS "Build focused lighting and local-shadow tests" OFF)
if(VOXEL_BUILD_LIGHTING_TESTS)
    enable_testing()
    add_executable(LightingTests
        tests/LightingTests.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Shader.cpp
    )
    target_include_directories(LightingTests PRIVATE include ${GLM_ROOT})
    target_link_libraries(LightingTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME lighting_data COMMAND LightingTests)
    add_test(NAME lighting_rendering COMMAND LightingTests --render)
    set_tests_properties(lighting_data lighting_rendering PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

option(VOXEL_BUILD_RENDERER_TESTS "Build rendering scalability tests" OFF)
if(VOXEL_BUILD_RENDERER_TESTS)
    enable_testing()
    add_executable(RendererBlockAnimationTests
        tests/renderer_tests/BlockAnimationTests.cpp
        src/AtlasTexture.cpp
        src/BlockAnimation.cpp
        src/BlockModelLoader.cpp
    )
    target_include_directories(RendererBlockAnimationTests PRIVATE include ${GLM_ROOT} ${STB_ROOT} ${tinygltf_SOURCE_DIR})
    target_link_libraries(RendererBlockAnimationTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_block_animation COMMAND RendererBlockAnimationTests)
    set_tests_properties(renderer_block_animation PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_executable(RendererBlockLightingTests
        tests/renderer_tests/BlockLightingTests.cpp
        src/BlockAnimation.cpp
        src/AtlasTexture.cpp
        src/BlockLighting.cpp
        src/BlockModelLoader.cpp
        src/Camera.cpp
        src/Chunk.cpp
        src/CubeMesh.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/Grid.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Shader.cpp
        src/TransparentRenderQueue.cpp
    )
    target_include_directories(RendererBlockLightingTests PRIVATE include ${GLM_ROOT} ${STB_ROOT} ${tinygltf_SOURCE_DIR})
    target_link_libraries(RendererBlockLightingTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_block_lighting COMMAND RendererBlockLightingTests)
    set_tests_properties(renderer_block_lighting PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_executable(RendererLightingScaleTests
        tests/renderer_tests/LightingScaleTests.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Shader.cpp
    )
    target_include_directories(RendererLightingScaleTests PRIVATE include ${GLM_ROOT})
    target_link_libraries(RendererLightingScaleTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_lighting_scale COMMAND RendererLightingScaleTests)
    set_tests_properties(renderer_lighting_scale PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_executable(RendererTranslucentGeometryTests
        tests/renderer_tests/TranslucentGeometryTests.cpp
        src/AtlasTexture.cpp
        src/Chunk.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Shader.cpp
        src/TransparentRenderQueue.cpp
    )
    target_include_directories(RendererTranslucentGeometryTests PRIVATE include ${GLM_ROOT} ${STB_ROOT})
    target_link_libraries(RendererTranslucentGeometryTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_translucent_geometry COMMAND RendererTranslucentGeometryTests)
    set_tests_properties(renderer_translucent_geometry PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_executable(RendererPlayerShadowTests
        tests/renderer_tests/PlayerShadowBoundsTests.cpp
        src/AnimationHandler.cpp
        src/AtlasTexture.cpp
        src/BlockModelLoader.cpp
        src/CapeModel.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/JSON.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/PlayerModel.cpp
        src/Shader.cpp
        src/SkinTexture.cpp
    )
    target_include_directories(RendererPlayerShadowTests PRIVATE include ${GLM_ROOT} ${STB_ROOT} ${tinygltf_SOURCE_DIR})
    target_link_libraries(RendererPlayerShadowTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_player_shadows COMMAND RendererPlayerShadowTests)
    set_tests_properties(renderer_player_shadows PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    add_executable(RendererHeldAtlasTests
        tests/renderer_tests/HeldAtlasTests.cpp
        src/BlockAnimation.cpp
        src/AtlasTexture.cpp
        src/BlockModelLoader.cpp
        src/CubeMesh.cpp
        src/DataFormat.cpp
        src/DataSchema.cpp
        src/HandModel.cpp
        src/Lighting.cpp
        src/LightingRenderer.cpp
        src/Shader.cpp
        src/SkinTexture.cpp
    )
    target_include_directories(RendererHeldAtlasTests PRIVATE include ${GLM_ROOT} ${STB_ROOT} ${tinygltf_SOURCE_DIR})
    target_link_libraries(RendererHeldAtlasTests PRIVATE ${SDL3_LINK_TARGET} OpenGL::GL)
    add_test(NAME renderer_held_atlas COMMAND RendererHeldAtlasTests)
    set_tests_properties(renderer_held_atlas PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

if(WIN32)
    target_link_libraries(VoxelEngine PRIVATE ole32 shell32)
endif()

if(MINGW)
    target_link_options(VoxelEngine PRIVATE -static-libgcc -static-libstdc++)
    get_filename_component(MINGW_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(MINGW_WINPTHREAD_DLL "${MINGW_COMPILER_DIR}/libwinpthread-1.dll")
    if(NOT EXISTS "${MINGW_WINPTHREAD_DLL}")
        message(FATAL_ERROR "The MinGW runtime libwinpthread-1.dll was not found.")
    endif()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(VoxelEngine PRIVATE
        -Wno-language-extension-token
        -Wno-deprecated-literal-operator
    )
endif()

if(APPLE)
    set_target_properties(VoxelEngine PROPERTIES
        BUILD_RPATH "@loader_path"
        INSTALL_RPATH "@loader_path"
    )
elseif(UNIX)
    set_target_properties(VoxelEngine PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()

if(SDL3_RUNTIME_TARGET)
    add_custom_command(TARGET VoxelEngine POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${SDL3_RUNTIME_TARGET}>"
            "$<TARGET_FILE_DIR:VoxelEngine>/$<TARGET_FILE_NAME:${SDL3_RUNTIME_TARGET}>"
        COMMENT "Copying the linked SDL3 runtime to the output directory"
    )
endif()

if(MINGW_WINPTHREAD_DLL)
    add_custom_command(TARGET VoxelEngine POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MINGW_WINPTHREAD_DLL}"
            "$<TARGET_FILE_DIR:VoxelEngine>/libwinpthread-1.dll"
        COMMENT "Copying the MinGW threading runtime to the output directory"
    )
endif()

add_custom_command(TARGET VoxelEngine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:VoxelEngine>/assets"
    COMMENT "Copying assets directory to output directory"
)

set(STANDALONE_OUTPUT_DIR "${CMAKE_BINARY_DIR}/standalone/$<CONFIG>")
add_custom_target(standalone
    COMMAND ${CMAKE_COMMAND} -E make_directory "${STANDALONE_OUTPUT_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:VoxelEngine>"
        "${STANDALONE_OUTPUT_DIR}/$<TARGET_FILE_NAME:VoxelEngine>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "${STANDALONE_OUTPUT_DIR}/assets"
    DEPENDS VoxelEngine
    COMMENT "Creating standalone runtime folder"
)

if(SDL3_RUNTIME_TARGET)
    add_custom_command(TARGET standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:${SDL3_RUNTIME_TARGET}>"
            "${STANDALONE_OUTPUT_DIR}/$<TARGET_FILE_NAME:${SDL3_RUNTIME_TARGET}>"
        COMMENT "Adding the linked SDL3 runtime to the standalone folder"
    )
endif()

if(MINGW_WINPTHREAD_DLL)
    add_custom_command(TARGET standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MINGW_WINPTHREAD_DLL}"
            "${STANDALONE_OUTPUT_DIR}/libwinpthread-1.dll"
        COMMENT "Adding the MinGW threading runtime to the standalone folder"
    )
endif()

install(TARGETS VoxelEngine
    RUNTIME DESTINATION .
)
install(DIRECTORY "${CMAKE_SOURCE_DIR}/assets" DESTINATION .)

if(SDL3_RUNTIME_TARGET)
    install(FILES "$<TARGET_FILE:${SDL3_RUNTIME_TARGET}>" DESTINATION .)
endif()
if(MINGW_WINPTHREAD_DLL)
    install(FILES "${MINGW_WINPTHREAD_DLL}" DESTINATION .)
endif()

set(CPACK_PACKAGE_NAME "VoxelEngine")
set(CPACK_PACKAGE_VENDOR "VoxelEngine")
set(CPACK_PACKAGE_VERSION "0.1.0")
if(WIN32)
    set(CPACK_GENERATOR "ZIP")
elseif(UNIX AND NOT APPLE)
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)

set(VOXEL_WINDOWS_TOOLCHAIN_FILE "" CACHE FILEPATH "Toolchain file used to cross-compile Windows build when host is not Windows")
set(VOXEL_LINUX_TOOLCHAIN_FILE "" CACHE FILEPATH "Toolchain file used to cross-compile Linux build when host is not Linux")

set(VOXEL_WINDOWS_BUILD_DIR "${CMAKE_BINARY_DIR}/cross/windows")
set(VOXEL_LINUX_BUILD_DIR "${CMAKE_BINARY_DIR}/cross/linux")

if(WIN32)
    add_custom_target(standalone-windows
        COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --config Release --target standalone
        COMMENT "Building standalone Windows bundle"
    )
else()
    if(NOT VOXEL_WINDOWS_TOOLCHAIN_FILE)
        add_custom_target(standalone-windows
            COMMAND ${CMAKE_COMMAND} -E echo "Error: VOXEL_WINDOWS_TOOLCHAIN_FILE is required to build Windows from a non-Windows host."
            COMMAND ${CMAKE_COMMAND} -E false
            COMMENT "Windows cross-build unavailable without toolchain"
        )
    else()
        add_custom_target(standalone-windows
            COMMAND ${CMAKE_COMMAND} -S "${CMAKE_SOURCE_DIR}" -B "${VOXEL_WINDOWS_BUILD_DIR}"
                -DCMAKE_TOOLCHAIN_FILE:FILEPATH="${VOXEL_WINDOWS_TOOLCHAIN_FILE}"
                -DCMAKE_SYSTEM_NAME=Windows
                -DVOXEL_WINDOWS_TOOLCHAIN_FILE:FILEPATH="${VOXEL_WINDOWS_TOOLCHAIN_FILE}"
                -DVOXEL_LINUX_TOOLCHAIN_FILE:FILEPATH="${VOXEL_LINUX_TOOLCHAIN_FILE}"
                -DCMAKE_BUILD_TYPE=Release
            COMMAND ${CMAKE_COMMAND} --build "${VOXEL_WINDOWS_BUILD_DIR}" --config Release --target standalone
            COMMENT "Cross-building standalone Windows bundle"
        )
    endif()
endif()

if(UNIX AND NOT APPLE)
    add_custom_target(standalone-linux
        COMMAND ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}" --config Release --target standalone
        COMMENT "Building standalone Linux bundle"
    )
else()
    if(NOT VOXEL_LINUX_TOOLCHAIN_FILE)
        add_custom_target(standalone-linux
            COMMAND ${CMAKE_COMMAND} -E echo "Error: VOXEL_LINUX_TOOLCHAIN_FILE is required to build Linux from a non-Linux host."
            COMMAND ${CMAKE_COMMAND} -E false
            COMMENT "Linux cross-build unavailable without toolchain"
        )
    else()
        add_custom_target(standalone-linux
            COMMAND ${CMAKE_COMMAND} -S "${CMAKE_SOURCE_DIR}" -B "${VOXEL_LINUX_BUILD_DIR}"
                -DCMAKE_TOOLCHAIN_FILE:FILEPATH="${VOXEL_LINUX_TOOLCHAIN_FILE}"
                -DCMAKE_SYSTEM_NAME=Linux
                -DVOXEL_WINDOWS_TOOLCHAIN_FILE:FILEPATH="${VOXEL_WINDOWS_TOOLCHAIN_FILE}"
                -DVOXEL_LINUX_TOOLCHAIN_FILE:FILEPATH="${VOXEL_LINUX_TOOLCHAIN_FILE}"
                -DCMAKE_BUILD_TYPE=Release
            COMMAND ${CMAKE_COMMAND} --build "${VOXEL_LINUX_BUILD_DIR}" --config Release --target standalone
            COMMENT "Cross-building standalone Linux bundle"
        )
    endif()
endif()

add_custom_target(standalone-all-platforms
    DEPENDS standalone-windows standalone-linux
    COMMENT "Building standalone bundles for Windows and Linux"
)

if(MSVC)
    target_compile_options(VoxelEngine PRIVATE /W4 /permissive-)
else()
    target_compile_options(VoxelEngine PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND WIN32)
    target_compile_definitions(VoxelEngine PRIVATE _ALLOW_COMPILER_AND_STL_VERSION_MISMATCH)
endif()
