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
    add_executable(page_model_test tests/page_model_test.cpp)
    target_include_directories(page_model_test PRIVATE src)
    target_compile_features(page_model_test PRIVATE cxx_std_17)
    target_compile_options(page_model_test PRIVATE -Wall -Wextra -Werror)
    add_test(NAME guest_host_page_model COMMAND page_model_test)
endif()

if(TOTK_PC_SOURCE)
    if(NOT EXISTS "${TOTK_PC_SOURCE}/runtime/platform/platform.h")
        message(FATAL_ERROR "TOTK_PC_SOURCE must contain the pinned PC runtime")
    endif()
    add_executable(platform_contract tests/platform_contract.c src/platform/time_posix.c)
    add_executable(alloc_contract tests/alloc_contract.c src/platform/alloc_posix.c)
    target_include_directories(alloc_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(alloc_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    add_executable(thread_contract tests/thread_contract.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    add_executable(lifecycle_contract tests/lifecycle_contract.c
        src/platform/thread_posix.c src/platform/time_posix.c src/platform/event.c src/platform/sync_posix.c)
    target_include_directories(lifecycle_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(lifecycle_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    add_executable(guest_memory_contract tests/guest_memory_contract.c
        src/platform/lab_guest_memory.c src/platform/lab_vm.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(guest_memory_contract PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(guest_memory_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    add_executable(memory_tracking_contract tests/memory_tracking_contract.c
        src/platform/lab_guest_memory.c src/platform/lab_vm.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(memory_tracking_contract PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(memory_tracking_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    add_executable(vector_atomic_contract tests/vector_atomic_contract.c
        src/platform/lab_guest_memory.c src/platform/lab_vm.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(vector_atomic_contract PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(vector_atomic_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    add_executable(sync_contract tests/sync_contract.c src/platform/sync_posix.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    add_executable(rmutex_contract tests/rmutex_contract.c src/platform/rmutex_posix.c
        src/platform/event.c src/platform/sync_posix.c src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(rmutex_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(rmutex_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(event_contract tests/event_contract.c src/platform/event.c
        src/platform/sync_posix.c src/platform/thread_posix.c src/platform/time_posix.c)
    add_executable(fiber_contract tests/fiber_contract.c src/platform/fiber_posix.c
        src/platform/sched_posix.c src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(fiber_contract PRIVATE src src/platform "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(fiber_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(sched_contract tests/sched_contract.c src/platform/sched_posix.c
        src/platform/thread_posix.c src/platform/time_posix.c)
    target_include_directories(sched_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(sched_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(clock_contract tests/clock_contract.c src/platform/clock_posix.c)
    target_include_directories(clock_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(clock_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(mem_contract tests/mem_contract.c src/platform/mem_posix.c)
    target_include_directories(mem_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(mem_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(mem_contract_16k tests/mem_contract.c src/platform/mem_posix.c)
    target_include_directories(mem_contract_16k PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(mem_contract_16k PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    target_compile_definitions(mem_contract_16k PRIVATE TOTK_LAB_MEM_GRANULE=16384u)
    add_executable(vm_contract tests/vm_contract.c src/platform/lab_vm.c)
    target_include_directories(vm_contract PRIVATE src)
    target_compile_options(vm_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)

    # One console-oriented runner reuses the original suites without duplicating
    # test bodies. Renaming is private to each object target, not global macros.
    add_executable(totk_lab_diagnostic src/diagnostic.cpp
        src/platform/alloc_posix.c src/platform/event.c src/platform/sync_posix.c
        src/platform/thread_posix.c src/platform/time_posix.c src/platform/lab_vm.c
        src/platform/lab_guest_memory.c src/platform/rmutex_posix.c)
    target_compile_features(totk_lab_diagnostic PRIVATE cxx_std_17)
    target_include_directories(totk_lab_diagnostic PRIVATE
        "${TOTK_PC_SOURCE}/runtime/platform" src)
    target_compile_options(totk_lab_diagnostic PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
    set(diagnostic_suites platform alloc thread sync event vm cpu_platform lifecycle guest_memory memory_tracking rmutex)
    set(diagnostic_entries time alloc thread sync event vm cpu lifecycle guest_memory memory_tracking rmutex)
    foreach(index RANGE 0 10)
        list(GET diagnostic_suites ${index} suite)
        list(GET diagnostic_entries ${index} entry)
        add_library(diagnostic_${suite} OBJECT tests/${suite}_contract.c)
        target_compile_definitions(diagnostic_${suite} PRIVATE main=lab_${entry}_test)
        target_include_directories(diagnostic_${suite} PRIVATE
            "${TOTK_PC_SOURCE}/runtime/platform" src)
        target_include_directories(diagnostic_${suite} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
        target_compile_options(diagnostic_${suite} PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
        target_sources(totk_lab_diagnostic PRIVATE $<TARGET_OBJECTS:diagnostic_${suite}>)
    endforeach()
    target_include_directories(event_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(event_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    target_include_directories(sync_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(sync_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    target_include_directories(thread_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(thread_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    target_include_directories(platform_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(platform_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    if(TOTK_LAB_PS4)
        # Compile every current adapter against the real SDK, including the
        # read-only file subset whose synthetic fixtures are host-only.
        # An archive is not a runtime link or an executable correctness test.
        add_library(ps4_adapter_compile STATIC src/platform/alloc_posix.c
            src/platform/event.c src/platform/file_posix.c src/platform/sync_posix.c
            src/platform/thread_posix.c src/platform/time_posix.c src/platform/lab_vm.c
            src/platform/lab_guest_memory.c src/platform/lab_stream.c src/platform/lab_io_queue.c
            src/platform/rmutex_posix.c)
        target_include_directories(ps4_adapter_compile PRIVATE
            "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(ps4_adapter_compile PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
        foreach(target lifecycle_contract guest_memory_contract memory_tracking_contract rmutex_contract vector_atomic_contract)
            ps4_kit_app(${target})
            target_link_options(${target} PRIVATE
                --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        endforeach()
        target_compile_definitions(totk_lab_diagnostic PRIVATE TOTK_LAB_PS4=1)
        ps4_kit_app(totk_lab_diagnostic)
        target_link_options(totk_lab_diagnostic PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(vm_contract)
        target_link_options(vm_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(alloc_contract)
        target_link_options(alloc_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(event_contract)
        target_link_options(event_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(sync_contract)
        target_link_options(sync_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(thread_contract)
        target_link_options(thread_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(platform_contract)
        target_link_options(platform_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        # Opt-in scheduling bring-up (TOTK_LAB_SCHED=1 in scripts/build-adapters.sh). Kept apart from
        # ps4_adapter_compile so a kit API that is still unverified (thread-local storage, sched_yield,
        # lazy stack commit) cannot break the archive and EBOOTs that already build.
        add_library(ps4_sched_compile STATIC src/platform/fiber_posix.c src/platform/sched_posix.c)
        target_include_directories(ps4_sched_compile PRIVATE src/platform
            "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(ps4_sched_compile PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
        foreach(target fiber_contract sched_contract)
            target_compile_definitions(${target} PRIVATE TOTK_LAB_PS4=1)
            ps4_kit_app(${target})
            target_link_options(${target} PRIVATE
                --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        endforeach()
    else()
        find_package(Threads REQUIRED)
        add_executable(rmutex_failure_contract tests/rmutex_failure_contract.c src/platform/rmutex_posix.c)
        target_include_directories(rmutex_failure_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(rmutex_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(rmutex_failure_contract PRIVATE Threads::Threads)
        foreach(symbol malloc pthread_mutexattr_init pthread_mutexattr_settype pthread_mutex_init)
            target_link_options(rmutex_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        add_test(NAME upstream_rmutex_failure_contract COMMAND rmutex_failure_contract)
        set_tests_properties(upstream_rmutex_failure_contract PROPERTIES TIMEOUT 30)
        add_executable(once_contract tests/once_contract.c src/platform/thread_posix.c src/platform/time_posix.c)
        target_include_directories(once_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(once_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(once_contract PRIVATE Threads::Threads)
        target_link_options(once_contract PRIVATE -Wl,--wrap=pthread_cond_wait -Wl,--wrap=plat_sleep_ms)
        add_test(NAME upstream_once_contract COMMAND once_contract)
        set_tests_properties(upstream_once_contract PROPERTIES TIMEOUT 45)
        target_link_libraries(fiber_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_fiber_contract COMMAND fiber_contract)
        set_tests_properties(upstream_fiber_contract PROPERTIES TIMEOUT 60)
        target_link_libraries(sched_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_sched_contract COMMAND sched_contract)
        set_tests_properties(upstream_sched_contract PROPERTIES TIMEOUT 60)
        # The same test with the console cap applied: proves the cap clamps and never raises.
        add_test(NAME upstream_clock_contract COMMAND clock_contract)
        set_tests_properties(upstream_clock_contract PROPERTIES TIMEOUT 60)

        target_link_libraries(mem_contract PRIVATE Threads::Threads)
        target_link_libraries(mem_contract_16k PRIVATE Threads::Threads)
        add_test(NAME upstream_mem_contract COMMAND mem_contract)
        add_test(NAME upstream_mem_16k_contract COMMAND mem_contract_16k)

        add_executable(fs_contract tests/fs_contract.c src/platform/fs_posix.c src/platform/file_posix.c)
        target_include_directories(fs_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(fs_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        add_test(NAME upstream_fs_contract COMMAND fs_contract)
        set_tests_properties(upstream_fs_contract PROPERTIES TIMEOUT 60)

        add_executable(proc_contract tests/proc_contract.c src/platform/proc_posix.c
            src/platform/time_posix.c)
        target_include_directories(proc_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(proc_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(proc_contract PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME upstream_proc_contract COMMAND proc_contract)
        set_tests_properties(upstream_proc_contract PROPERTIES TIMEOUT 120)

        add_executable(intr_contract tests/intr_contract.c src/platform/intr_posix.c src/platform/time_posix.c)
        target_include_directories(intr_contract PRIVATE src/platform "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(intr_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(intr_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_intr_contract COMMAND intr_contract)
        set_tests_properties(upstream_intr_contract PROPERTIES TIMEOUT 120)

        add_executable(sched_contract_cap tests/sched_contract.c src/platform/sched_posix.c
            src/platform/thread_posix.c src/platform/time_posix.c)
        target_include_directories(sched_contract_cap PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(sched_contract_cap PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_compile_definitions(sched_contract_cap PRIVATE TOTK_LAB_USABLE_CPU_CAP=1)
        target_link_libraries(sched_contract_cap PRIVATE Threads::Threads)
        add_test(NAME upstream_sched_cap_contract COMMAND sched_contract_cap)
        set_tests_properties(upstream_sched_cap_contract PROPERTIES TIMEOUT 60)
        add_executable(fiber_failure_contract tests/fiber_failure_contract.c src/platform/fiber_posix.c)
        target_include_directories(fiber_failure_contract PRIVATE src src/platform "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(fiber_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        foreach(symbol calloc mmap mprotect munmap)
            target_link_options(fiber_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        add_test(NAME upstream_fiber_failure_contract COMMAND fiber_failure_contract)
        set_tests_properties(upstream_fiber_failure_contract PROPERTIES TIMEOUT 30)
        add_executable(thread_failure_contract tests/thread_failure_contract.c
            src/platform/thread_posix.c src/platform/time_posix.c)
        target_include_directories(thread_failure_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(thread_failure_contract PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(thread_failure_contract PRIVATE Threads::Threads)
        target_link_options(thread_failure_contract PRIVATE -Wl,--wrap=pthread_mutex_init
            -Wl,--wrap=pthread_cond_init -Wl,--wrap=pthread_attr_init -Wl,--wrap=pthread_create)
        add_test(NAME upstream_thread_failure_contract COMMAND thread_failure_contract)
        set_tests_properties(upstream_thread_failure_contract PROPERTIES TIMEOUT 30)
        foreach(target lifecycle_contract guest_memory_contract memory_tracking_contract rmutex_contract vector_atomic_contract)
            target_link_libraries(${target} PRIVATE Threads::Threads)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 45)
        endforeach()
        add_executable(vm_failure_contract tests/vm_failure_contract.c src/platform/lab_vm.c)
        target_include_directories(vm_failure_contract PRIVATE src)
        target_compile_options(vm_failure_contract PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
        target_link_options(vm_failure_contract PRIVATE -Wl,--wrap=mprotect -Wl,--wrap=munmap)
        add_test(NAME upstream_vm_failure_contract COMMAND vm_failure_contract)
        set_tests_properties(upstream_vm_failure_contract PROPERTIES TIMEOUT 15)
        target_link_libraries(totk_lab_diagnostic PRIVATE Threads::Threads m)
        add_test(NAME upstream_diagnostic_contract COMMAND totk_lab_diagnostic)
        set_tests_properties(upstream_diagnostic_contract PROPERTIES TIMEOUT 140)
        add_test(NAME upstream_vm_contract COMMAND vm_contract)
        set_tests_properties(upstream_vm_contract PROPERTIES TIMEOUT 30)
        # Synthetic CPU helpers + adapters only; no dispatch/runtime stubs.
        add_executable(cpu_platform_contract tests/cpu_platform_contract.c
            src/platform/alloc_posix.c src/platform/event.c src/platform/sync_posix.c
            src/platform/thread_posix.c src/platform/time_posix.c)
        # cpu.h transitively includes Clang-specific SIMD builtins. Treat pinned
        # third-party headers as system headers; our own sources retain -Werror.
        target_include_directories(cpu_platform_contract SYSTEM PRIVATE
            "${TOTK_PC_SOURCE}/runtime")
        target_include_directories(cpu_platform_contract PRIVATE
            "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(cpu_platform_contract PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
        target_link_libraries(cpu_platform_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_cpu_platform_contract COMMAND cpu_platform_contract)
        set_tests_properties(upstream_cpu_platform_contract PROPERTIES TIMEOUT 45)
        # Fixtures use host temporary files; no console filesystem assumptions.
        add_executable(file_contract tests/file_contract.c src/platform/file_posix.c
            src/platform/thread_posix.c src/platform/time_posix.c)
        target_include_directories(file_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(file_contract PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(file_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_file_contract COMMAND file_contract)
        set_tests_properties(upstream_file_contract PROPERTIES TIMEOUT 30)
        add_executable(file_metadata_contract tests/file_metadata_contract.c src/platform/file_posix.c)
        add_executable(file_failure_contract tests/file_failure_contract.c src/platform/file_posix.c)
        target_link_options(file_failure_contract PRIVATE -Wl,--wrap=malloc -Wl,--wrap=open
            -Wl,--wrap=stat -Wl,--wrap=fstat -Wl,--wrap=pread)
        add_executable(stream_contract tests/stream_contract.c src/platform/lab_stream.c
            src/platform/file_posix.c src/platform/lab_guest_memory.c src/platform/lab_vm.c
            src/platform/thread_posix.c src/platform/time_posix.c)
        target_link_options(stream_contract PRIVATE -Wl,--wrap=malloc
            -Wl,--wrap=plat_file_id -Wl,--wrap=plat_file_pread)
        add_executable(scatter_contract tests/scatter_contract.c src/platform/lab_stream.c
            src/platform/file_posix.c src/platform/lab_guest_memory.c src/platform/lab_vm.c)
        target_link_options(scatter_contract PRIVATE -Wl,--wrap=plat_file_pread)
        target_link_libraries(scatter_contract PRIVATE Threads::Threads)
        target_link_libraries(stream_contract PRIVATE Threads::Threads)
        foreach(target file_metadata_contract file_failure_contract stream_contract scatter_contract)
            target_include_directories(${target} PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 45)
        endforeach()
        foreach(target io_queue_contract io_queue_failure_contract)
            add_executable(${target} tests/${target}.c src/platform/lab_io_queue.c
                src/platform/lab_stream.c src/platform/file_posix.c
                src/platform/lab_guest_memory.c src/platform/lab_vm.c
                src/platform/thread_posix.c src/platform/time_posix.c)
            target_include_directories(${target} PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma)
            target_link_libraries(${target} PRIVATE Threads::Threads)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 60)
        endforeach()
        target_link_options(io_queue_contract PRIVATE -Wl,--wrap=lab_stream_read -Wl,--wrap=pthread_join)
        foreach(symbol calloc pthread_mutex_init pthread_mutex_destroy pthread_condattr_init
                pthread_condattr_setclock pthread_condattr_destroy pthread_cond_init pthread_cond_destroy
                pthread_attr_init pthread_attr_setstacksize pthread_attr_destroy pthread_create
                plat_file_open plat_file_close)
            target_link_options(io_queue_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        add_test(NAME upstream_alloc_contract COMMAND alloc_contract)
        set_tests_properties(upstream_alloc_contract PROPERTIES TIMEOUT 15)
        target_link_libraries(event_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_event_contract COMMAND event_contract)
        set_tests_properties(upstream_event_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(sync_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_sync_contract COMMAND sync_contract)
        set_tests_properties(upstream_sync_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(thread_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_thread_contract COMMAND thread_contract)
        set_tests_properties(upstream_thread_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(platform_contract PRIVATE m)
        add_test(NAME upstream_platform_contract COMMAND platform_contract)
        set_tests_properties(upstream_platform_contract PROPERTIES TIMEOUT 15)
    endif()
endif()
