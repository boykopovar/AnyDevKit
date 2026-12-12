include_guard(GLOBAL)

function(anydevkit_use_release_headers target)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    include(FetchContent)
    FetchContent_Declare(AnyDevKitPrxHeaders
        URL "https://github.com/boykopovar/AnyPS5/releases/download/v0.1.6/prx-headers-v0.1.6.zip"
        URL_HASH SHA256=00aa708a4a9c9ccfd9f576d159550f3c3895b0d472fe5c7cc2a3f41bcaa9a483
    )
    FetchContent_MakeAvailable(AnyDevKitPrxHeaders)
    set(headers "${anydevkitprxheaders_SOURCE_DIR}/include/anyps5")
    if(NOT EXISTS "${headers}/prx/libc/libc.hpp")
        message(FATAL_ERROR "Missing AnyPS5 public release headers")
    endif()
    target_include_directories(${target} SYSTEM PRIVATE "${headers}")
endfunction()

