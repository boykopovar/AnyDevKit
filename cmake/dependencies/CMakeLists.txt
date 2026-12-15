set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_SPIRV ON CACHE BOOL "" FORCE)
add_subdirectory("${PROJECT_SOURCE_DIR}/3rdparty/glslang" glslang)
include(Psbc.cmake)
include(NidPatcher.cmake)
include(LodePng.cmake)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
add_subdirectory("${PROJECT_SOURCE_DIR}/3rdparty/json" "${CMAKE_CURRENT_BINARY_DIR}/json" EXCLUDE_FROM_ALL)

add_subdirectory("${PROJECT_SOURCE_DIR}/3rdparty/ps5-nid-map" "${CMAKE_CURRENT_BINARY_DIR}/ps5-nid-map" EXCLUDE_FROM_ALL)

if(ANYDEVKIT_NATIVE_SETUP)
    include(NativeSetup.cmake)
endif()

