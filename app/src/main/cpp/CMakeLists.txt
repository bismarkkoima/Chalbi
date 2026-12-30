cmake_minimum_required(VERSION 3.22)
project(chalbi3d CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# glslc ships with the NDK. Desktop builds take it from there or from PATH.
file(GLOB ndk_glslc_dirs "${ANDROID_NDK}/shader-tools/*" "$ENV{ANDROID_HOME}/ndk/*/shader-tools/*")
find_program(GLSLC glslc HINTS ${ndk_glslc_dirs} NO_CMAKE_FIND_ROOT_PATH REQUIRED)
set(shader_dir ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(shader_out ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${shader_out})
foreach(shader trace_tile.comp tonemap.comp)
    add_custom_command(
        OUTPUT ${shader_out}/${shader}.inc
        COMMAND ${GLSLC} -O -Werror --target-env=vulkan1.0 -mfmt=num -I ${shader_dir} ${shader_dir}/${shader} -o ${shader_out}/${shader}.inc
        DEPENDS ${shader_dir}/${shader} ${shader_dir}/common.glsl
        VERBATIM)
    list(APPEND shader_incs ${shader_out}/${shader}.inc)
endforeach()

add_library(chalbi_engine STATIC
    engine/VulkanContext.cpp engine/MemoryBuffer.cpp engine/SceneManager.cpp
    engine/TileScheduler.cpp engine/RayTracer.cpp engine/Engine.cpp ${shader_incs})
target_include_directories(chalbi_engine PUBLIC engine PRIVATE ${shader_out})
target_compile_options(chalbi_engine PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

if(ANDROID)
    target_compile_definitions(chalbi_engine PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
    add_library(chalbi3d SHARED jni_bridge.cpp)
    target_compile_options(chalbi3d PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
    target_link_libraries(chalbi3d PRIVATE chalbi_engine vulkan android log)
    target_link_options(chalbi3d PRIVATE -Wl,-z,max-page-size=16384)
    target_link_libraries(chalbi_engine PUBLIC vulkan android log)
else()
    find_package(Vulkan REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(chalbi_engine PUBLIC Vulkan::Vulkan Threads::Threads)
endif()
