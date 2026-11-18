cmake_minimum_required(VERSION 3.18)
project(vulkan_triangle LANGUAGES CXX)

find_package(Vulkan REQUIRED)
find_package(glfw3 3.3 REQUIRED)
find_program(GLSLANG_VALIDATOR glslangValidator HINTS "$ENV{VULKAN_SDK}/bin" REQUIRED)

set(SHADER_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
foreach(STAGE vert frag)
    set(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.${STAGE}")
    set(OUTPUT "${SHADER_OUTPUT_DIR}/triangle.${STAGE}.spv")
    add_custom_command(OUTPUT "${OUTPUT}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SHADER_OUTPUT_DIR}"
        COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.0 "${SOURCE}" -o "${OUTPUT}"
        DEPENDS "${SOURCE}" VERBATIM)
    list(APPEND SHADER_BINARIES "${OUTPUT}")
endforeach()
add_custom_target(triangle_shaders DEPENDS ${SHADER_BINARIES})

add_executable(vulkan_triangle src/main.cpp)
target_compile_features(vulkan_triangle PRIVATE cxx_std_17)
target_link_libraries(vulkan_triangle PRIVATE Vulkan::Vulkan glfw)
target_compile_definitions(vulkan_triangle PRIVATE TRIANGLE_SHADER_DIR="${SHADER_OUTPUT_DIR}")
if(MSVC)
    target_compile_options(vulkan_triangle PRIVATE /W4)
else()
    target_compile_options(vulkan_triangle PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_dependencies(vulkan_triangle triangle_shaders)
