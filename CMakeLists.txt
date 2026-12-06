cmake_minimum_required(VERSION 3.20)
project(totk_ps4_lab VERSION 0.1.0 LANGUAGES C CXX ASM)

set(TOTK_PC_SOURCE "" CACHE PATH "Pinned PC reference for asset-free contract checks")

option(TOTK_LAB_PS4 "Build the asset-free PS4 platform probe" OFF)
if(TOTK_LAB_PS4)
    set(PS4_KIT "$ENV{PS4_KIT}" CACHE PATH "External ps4-kit checkout")
    if(NOT EXISTS "${PS4_KIT}/ps4-kit.cmake")
        message(FATAL_ERROR "Set PS4_KIT to an existing, reviewed ps4-kit checkout")
    endif()
    set(PS4_KIT_NETFS OFF CACHE BOOL "Network filesystems are not needed by the probe")
    include("${PS4_KIT}/ps4-kit.cmake")
endif()

add_executable(totk_lab_probe src/probe.cpp)
target_compile_features(totk_lab_probe PRIVATE cxx_std_17)
target_compile_options(totk_lab_probe PRIVATE -Wall -Wextra -Werror)
if(TOTK_LAB_PS4)
    target_compile_definitions(totk_lab_probe PRIVATE TOTK_LAB_PS4=1)
    target_compile_options(totk_lab_probe PRIVATE -march=btver2 -mno-avx2 -mno-fma)
    ps4_kit_app(totk_lab_probe)
    # Pull libc-only wrapped definitions in even when this tiny app does not
    # call them; otherwise create-fself sees unresolved plain-name imports.
    target_link_options(totk_lab_probe PRIVATE
        --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
else()
    enable_testing()
    add_test(NAME asset_free_probe COMMAND totk_lab_probe)
endif()

if(TOTK_PC_SOURCE)
    if(NOT EXISTS "${TOTK_PC_SOURCE}/runtime/platform/platform.h")
        message(FATAL_ERROR "TOTK_PC_SOURCE must contain the pinned PC runtime")
    endif()
    add_executable(platform_contract tests/platform_contract.c src/platform/time_posix.c)
    target_include_directories(platform_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(platform_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    if(TOTK_LAB_PS4)
        ps4_kit_app(platform_contract)
        target_link_options(platform_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    else()
        target_link_libraries(platform_contract PRIVATE m)
        add_test(NAME upstream_platform_contract COMMAND platform_contract)
        set_tests_properties(upstream_platform_contract PROPERTIES TIMEOUT 15)
    endif()
endif()
