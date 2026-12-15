add_library(AnyDevKitPublicSdk STATIC
    src/Project/Json.cpp
    src/Project/Metadata.cpp
    src/Application.cpp
    src/CommandLine/Help.cpp
    src/CommandLine/Arguments.cpp
    src/CommandLine/Options.cpp
    src/Commands/SetupCommand.cpp
    src/Commands/ProjectCommand.cpp
    src/Commands/BuildCommand.cpp
    src/Commands/MetadataCommand.cpp
    src/Commands/NidCommand.cpp
    src/Commands/ElfCommand.cpp
    src/Commands/PackagingCommand.cpp
    src/Commands/ShaderPipelineCommand.cpp
    src/Commands/ShaderCommand.cpp
    src/Shader/SpirvInput.cpp
    src/Shader/ShaderMetadata.cpp
    src/Shader/VertexAttribute.cpp
    src/IO/Files.cpp
    src/Pipeline/ApplicationBuilder.cpp
)
add_library(AnyDevKit::PublicSdk ALIAS AnyDevKitPublicSdk)
target_include_directories(AnyDevKitPublicSdk PUBLIC include)
target_compile_features(AnyDevKitPublicSdk PUBLIC cxx_std_20)
set_target_properties(AnyDevKitPublicSdk PROPERTIES CXX_EXTENSIONS OFF)
if(ANYDEVKIT_NATIVE_SETUP)
    target_sources(AnyDevKitPublicSdk PRIVATE src/Setup/Archives.cpp src/Setup/Downloads.cpp src/Setup/ElfImports.cpp src/Setup/Installer.cpp)
    target_include_directories(AnyDevKitPublicSdk PRIVATE "${PROJECT_SOURCE_DIR}/3rdparty/libarchive/libarchive")
    target_link_libraries(AnyDevKitPublicSdk PRIVATE archive_static libcurl_static AnyDevKit::Crypto)
    if(APPLE)
        target_link_libraries(AnyDevKitPublicSdk PRIVATE "-framework Security" "-framework CoreFoundation")
    endif()
    target_compile_definitions(AnyDevKitPublicSdk PRIVATE ANYDEVKIT_NATIVE_SETUP=1)
else()
    target_compile_definitions(AnyDevKitPublicSdk PRIVATE ANYDEVKIT_NATIVE_SETUP=0)
endif()
target_link_libraries(AnyDevKitPublicSdk PUBLIC
    AnyDevKit::EbootPackager
    AnyDevKit::PfsBuilder
    AnyDevKit::PkgPackager
    AnyDevKit::Ps5ElfBuilder
    AnyDevKit::LibcModuleBuilder
    AnyDevKit::AgcPackager
    PRIVATE
    nlohmann_json::nlohmann_json
    AnyDevKitNidCore
    AnyDevKit::FfpfscPackager
    AnyDevKit::KeystoneBuilder
    AnyDevKit::IconBuilder
    AnyDevKit::WindowsStartupBuilder
    AnyDevKit::ShaderCompiler
)
add_executable(adk src/Main.cpp)
target_link_libraries(adk PRIVATE AnyDevKit::PublicSdk)
set_target_properties(adk PROPERTIES CXX_EXTENSIONS OFF)
if(MINGW)
    find_package(Threads REQUIRED)
    target_link_options(adk PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_libraries(adk PRIVATE Threads::Threads)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        target_link_options(adk PRIVATE -fuse-ld=lld)
    endif()
endif()
install(TARGETS adk RUNTIME DESTINATION bin COMPONENT sdk)
install(DIRECTORY templates/ DESTINATION share/AnyDevKit/templates COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/cmake/sdk/" DESTINATION lib/cmake/AnyDevKit COMPONENT sdk)
install(DIRECTORY scripts/ DESTINATION tools COMPONENT sdk FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE)
foreach(platform LinuxStartup)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/core/Linker/${platform}/include/" DESTINATION "share/AnyDevKit/startup/${platform}/include" COMPONENT sdk)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/core/Linker/${platform}/src/" DESTINATION "share/AnyDevKit/startup/${platform}/src" COMPONENT sdk FILES_MATCHING PATTERN "*.cpp" PATTERN "*.S")
endforeach()
install(FILES "${PROJECT_SOURCE_DIR}/core/Linker/ElfLoaderStartup/src/Entry.cpp" DESTINATION share/AnyDevKit/startup/ElfLoaderStartup/src COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/core/Linker/ElfLoaderStartup/src/Exit.S" DESTINATION share/AnyDevKit/startup/ElfLoaderStartup/src COMPONENT sdk)
if(TARGET AnyDevKitWindowsStartup)
    install(TARGETS AnyDevKitWindowsStartup ARCHIVE DESTINATION lib COMPONENT sdk)
endif()

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(setupTestOptions)
    if(ANYDEVKIT_NATIVE_SETUP)
        list(APPEND setupTestOptions --native-setup)
    endif()
    add_test(NAME sdk_project_commands COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ProjectCommands.py" --adk "$<TARGET_FILE:adk>" --templates "${CMAKE_CURRENT_SOURCE_DIR}/templates" ${setupTestOptions})
    set_tests_properties(sdk_project_commands PROPERTIES TIMEOUT 60)
    find_program(ADK_TEST_CLANG NAMES clang++ REQUIRED)
    find_program(ADK_TEST_READOBJ NAMES llvm-readobj REQUIRED)
    add_test(NAME sdk_runtime_deployment COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/RuntimeDeployment.py" --clang "${ADK_TEST_CLANG}" --cmake "${CMAKE_COMMAND}" --readobj "${ADK_TEST_READOBJ}" --deploy "${PROJECT_SOURCE_DIR}/cmake/sdk/DeployRuntime.cmake" --directory "${CMAKE_CURRENT_BINARY_DIR}/runtime-tests")
    set_tests_properties(sdk_runtime_deployment PROPERTIES TIMEOUT 120)
endif()

install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/json/LICENSE.MIT" DESTINATION licences/json COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/json/LICENSE.MIT" DESTINATION share/AnyDevKit/licenses/json COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/3rdparty/json/LICENSES/" DESTINATION licences/json/LICENSES COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs/user/" DESTINATION share/AnyDevKit/docs COMPONENT sdk FILES_MATCHING PATTERN "*.md")

install(FILES "${PROJECT_SOURCE_DIR}/cmake/VerifyRuntimeImports.cmake" DESTINATION lib/cmake/AnyDevKit COMPONENT sdk)

install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/ps5-nid-map/LICENSE" DESTINATION licences/ps5-nid-map COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/ps5-nid-map/LICENSE" DESTINATION share/AnyDevKit/licenses/ps5-nid-map COMPONENT sdk)

install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/AnyPS5/core/libs/prx/libc/include/ApplicationHeap.hpp" DESTINATION share/AnyDevKit/startup/include/prx/libc/include COMPONENT sdk)

set(ANYDEVKIT_PACKAGE_VERSION "dev" CACHE STRING "SDK archive version")
if(NOT ANYDEVKIT_PACKAGE_VERSION MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$")
    message(FATAL_ERROR "Invalid SDK archive version")
endif()
target_compile_definitions(adk PRIVATE ANYDEVKIT_VERSION="${ANYDEVKIT_PACKAGE_VERSION}")
if(WIN32)
    set(sdkArchive "AnyDevKit-${ANYDEVKIT_PACKAGE_VERSION}-windows-x86_64.zip")
    set(sdkArchiveFormat zip)
elseif(APPLE)
    set(sdkArchive "AnyDevKit-${ANYDEVKIT_PACKAGE_VERSION}-macos-${CMAKE_SYSTEM_PROCESSOR}.tar.gz")
    set(sdkArchiveFormat gnutar)
else()
    set(sdkArchive "AnyDevKit-${ANYDEVKIT_PACKAGE_VERSION}-linux-x86_64.tar.gz")
    set(sdkArchiveFormat gnutar)
endif()
set(sdkDependencies adk)
foreach(startup AnyDevKitWindowsStartup AnyDevKitLinuxStartup)
    if(TARGET ${startup})
        list(APPEND sdkDependencies ${startup})
    endif()
endforeach()
add_custom_target(package_sdk
    COMMAND "${CMAKE_COMMAND}" "-DBUILD_DIRECTORY=${PROJECT_BINARY_DIR}" "-DPACKAGE_DIRECTORY=${PROJECT_BINARY_DIR}/sdk-package" "-DPACKAGE_NAME=${sdkArchive}" "-DARCHIVE_FORMAT=${sdkArchiveFormat}" -P "${PROJECT_SOURCE_DIR}/cmake/PackageSdk.cmake"
    DEPENDS ${sdkDependencies}
    VERBATIM)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION . COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSING" DESTINATION . COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION licences/AnyDevKit COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/licences/AnyDevKit-MIT-0.txt" DESTINATION licences/AnyDevKit COMPONENT sdk)

foreach(dependency AnyPS5 lodepng opengnm-psbc opengnm SPIRV-Headers)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/${dependency}/LICENSE" DESTINATION "licences/${dependency}" COMPONENT sdk)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/${dependency}/LICENSE" DESTINATION "share/AnyDevKit/licenses/${dependency}" COMPONENT sdk)
endforeach()
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/AnyPS5/core/libs/Winpthreads-COPYING.txt" "${PROJECT_SOURCE_DIR}/3rdparty/AnyPS5/core/libs/prx/libfontconfig/Unicode-LICENSE.txt" "${PROJECT_SOURCE_DIR}/3rdparty/AnyPS5/core/libs/prx/libSceNKWebKitRequirements/libxml2-NOTICES.txt" DESTINATION licences/AnyPS5 COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/opengnm-psbc/src/vulkan/runtime/radix_sort/LICENSE" DESTINATION licences/opengnm-psbc/radix_sort COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/3rdparty/SPIRV-Headers/LICENSES/" DESTINATION licences/SPIRV-Headers/LICENSES COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/glslang/LICENSE.txt" DESTINATION licences/glslang COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/glslang/LICENSE.txt" DESTINATION share/AnyDevKit/licenses/glslang COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/3rdparty/glslang/LICENSES/" DESTINATION licences/glslang/LICENSES COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/Vulkan-Headers/LICENSE.md" DESTINATION licences/Vulkan-Headers COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/3rdparty/Vulkan-Headers/LICENSES/" DESTINATION licences/Vulkan-Headers/LICENSES COMPONENT sdk)
install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/Vulkan-Headers/LICENSE.md" DESTINATION share/AnyDevKit/licenses/Vulkan-Headers COMPONENT sdk)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/3rdparty/Vulkan-Headers/LICENSES/" DESTINATION share/AnyDevKit/licenses/Vulkan-Headers COMPONENT sdk)
if(ANYDEVKIT_NATIVE_SETUP)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/curl/COPYING" DESTINATION licences/curl COMPONENT sdk)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/libarchive/COPYING" DESTINATION licences/libarchive COMPONENT sdk)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/zlib/LICENSE" DESTINATION licences/zlib COMPONENT sdk)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/xz/COPYING" "${PROJECT_SOURCE_DIR}/3rdparty/xz/COPYING.0BSD" DESTINATION licences/xz COMPONENT sdk)
    install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/mbedtls/LICENSE" DESTINATION licences/mbedtls COMPONENT sdk)
    if(NOT WIN32)
        install(FILES "${PROJECT_SOURCE_DIR}/3rdparty/mbedtls/framework/LICENSE" DESTINATION licences/mbedtls/framework COMPONENT sdk)
    endif()
endif()

