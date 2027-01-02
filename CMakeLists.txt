cmake_minimum_required(VERSION 3.20)
project(totk_ps4_lab VERSION 0.1.0 LANGUAGES C CXX ASM)

set(TOTK_PC_SOURCE "" CACHE PATH "Pinned PC reference for asset-free contract checks")

option(TOTK_LAB_PS4 "Build the asset-free PS4 platform probe" OFF)
option(TOTK_LAB_HOST_ZSTD "Build the hosted Zstandard resource contract" OFF)
option(TOTK_LAB_NATIVE_CODECS "Hosted libopus/libvpx playback and optional Vulkan replay" OFF)
option(TOTK_LAB_HOST_MEDIA_CODECS "Exercise generated Opus/VP9 fixtures through FFmpeg" OFF)
option(TOTK_LAB_HOST_VULKAN "Build the offscreen Vulkan draw probe" OFF)
option(TOTK_LAB_PS4_VULKAN "Build the offscreen draw probe with ps4-kit RADV" OFF)
set(LAB_VMA_HEADER_DIR "" CACHE PATH "VMA 3.4.0 header directory for the hosted pinned NVN texture probe")
if(TOTK_LAB_PS4)
    set(PS4_KIT "$ENV{PS4_KIT}" CACHE PATH "External ps4-kit checkout")
    if(NOT EXISTS "${PS4_KIT}/ps4-kit.cmake")
        message(FATAL_ERROR "Set PS4_KIT to an existing, reviewed ps4-kit checkout")
    endif()
    set(PS4_KIT_NETFS OFF CACHE BOOL "Network filesystems are not needed by the probe")
    include("${PS4_KIT}/ps4-kit.cmake")
endif()

add_executable(totk_lab_probe src/probe.cpp src/probe_log.c)
target_compile_features(totk_lab_probe PRIVATE cxx_std_17)
target_compile_options(totk_lab_probe PRIVATE -Wall -Wextra -Werror)
set(media_playback_sources src/experimental/media_pcm.c src/experimental/media_session.c
    src/experimental/pad_motion.c src/experimental/pad_report.c)
set(media_device_sources src/media_device.c src/probe_log.c src/experimental/audio_grain.c
    src/experimental/media_pcm.c src/experimental/media_session.c)
set(native_texture_sources src/experimental/native_texture16.c src/experimental/native_dirty16.c
    src/experimental/native_invalidate16.c src/experimental/native_vm16.c src/experimental/vm_epoch.c
    src/experimental/resource_cache.c src/experimental/texture_cache.c)
if(TOTK_LAB_PS4)
    add_executable(totk_lab_soak_probe src/probe.cpp src/probe_log.c)
    target_compile_features(totk_lab_soak_probe PRIVATE cxx_std_17)
    target_compile_definitions(totk_lab_soak_probe PRIVATE LAB_PLATFORM_SOAK)
    target_compile_options(totk_lab_soak_probe PRIVATE -Wall -Wextra -Werror)
    add_executable(totk_lab_media_diagnostic src/media_diagnostic.cpp src/diagnostic_screen_ps4.cpp
        ${media_device_sources})
    target_compile_features(totk_lab_media_diagnostic PRIVATE cxx_std_17)
    target_compile_options(totk_lab_media_diagnostic PRIVATE -Wall -Wextra -Werror)
    target_compile_definitions(totk_lab_media_diagnostic PRIVATE LAB_MEDIA_SCREEN)
    target_link_libraries(totk_lab_media_diagnostic PRIVATE -lScePad -lSceUserService -lSceAudioOut -lSceVideoOut)
    foreach(target totk_lab_probe totk_lab_soak_probe totk_lab_media_diagnostic)
        target_compile_definitions(${target} PRIVATE TOTK_LAB_PS4=1)
        target_compile_options(${target} PRIVATE -march=btver2 -mno-avx2 -mno-fma)
        ps4_kit_app(${target})
        # Keep the kit's libc-only wrapper definitions in the EBOOT link.
        target_link_options(${target} PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    endforeach()
else()
    enable_testing()
    add_test(NAME asset_free_probe COMMAND totk_lab_probe)
    add_test(NAME asset_free_short_soak COMMAND totk_lab_probe --short-soak)
    set_tests_properties(asset_free_short_soak PROPERTIES TIMEOUT 10
        PASS_REGULAR_EXPRESSION "PASS platform soak elapsed_s=[1-9][0-9]* iterations=[1-9][0-9]*")
    add_executable(page_model_test tests/page_model_test.cpp)
    target_include_directories(page_model_test PRIVATE src)
    target_compile_features(page_model_test PRIVATE cxx_std_17)
    target_compile_options(page_model_test PRIVATE -Wall -Wextra -Werror)
    add_test(NAME guest_host_page_model COMMAND page_model_test)
    add_executable(diagnostic_journal_contract tests/diagnostic_journal_contract.c src/diagnostic_journal.c)
    target_include_directories(diagnostic_journal_contract PRIVATE src)
    target_compile_options(diagnostic_journal_contract PRIVATE -Wall -Wextra -Werror)
    foreach(symbol write fsync close)
        target_link_options(diagnostic_journal_contract PRIVATE -Wl,--wrap=${symbol})
    endforeach()
    add_test(NAME diagnostic_journal_contract COMMAND diagnostic_journal_contract)
    set_tests_properties(diagnostic_journal_contract PROPERTIES TIMEOUT 30)

    find_package(Threads REQUIRED)
    add_executable(media_playback_contract tests/media_playback_contract.c ${media_playback_sources})
    add_executable(native_texture16_contract tests/native_texture16_contract.c ${native_texture_sources})
    target_link_libraries(native_texture16_contract PRIVATE Threads::Threads)
    foreach(target media_playback_contract native_texture16_contract)
        target_include_directories(${target} PRIVATE src/experimental)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        add_test(NAME hosted_${target} COMMAND ${target})
    endforeach()
    add_executable(media_device_contract tests/media_device_contract.c ${media_device_sources})
    target_include_directories(media_device_contract PRIVATE src tests)
    target_compile_definitions(media_device_contract PRIVATE LAB_MEDIA_FAKE)
    target_compile_options(media_device_contract PRIVATE -Wall -Wextra -Werror)
    add_test(NAME hosted_media_device_contract COMMAND media_device_contract)
    set_tests_properties(hosted_media_device_contract PROPERTIES TIMEOUT 15)
    add_executable(media_session_contract tests/media_session_contract.c src/experimental/media_session.c)
    add_executable(boot_session_contract tests/boot_session_contract.c
        src/experimental/boot_checkpoint.c src/diagnostic_journal.c src/experimental/media_session.c
        src/experimental/module_manifest.c src/experimental/native_image16.c
        src/experimental/native_layout16.c src/experimental/native_vm16.c src/experimental/resource_cache.c)
    target_include_directories(boot_session_contract PRIVATE src/experimental)
    target_compile_options(boot_session_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    target_link_libraries(boot_session_contract PRIVATE Threads::Threads)
    add_executable(boot_checkpoint_contract tests/boot_checkpoint_contract.c
        src/experimental/boot_checkpoint.c src/diagnostic_journal.c)
    add_executable(pipeline_warmup_contract tests/pipeline_warmup_contract.c
        src/experimental/pipeline_warmup.c)
    target_include_directories(pipeline_warmup_contract PRIVATE src/experimental)
    add_test(NAME hosted_pipeline_warmup_contract COMMAND pipeline_warmup_contract)
    set_tests_properties(hosted_pipeline_warmup_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pipeline warmup contract: warmup_queue=4 cache_slots=16")
    add_executable(resource_cache_contract tests/resource_cache_contract.c
        src/experimental/resource_cache.c)
    target_include_directories(resource_cache_contract PRIVATE src/experimental)
    add_test(NAME hosted_resource_cache_contract COMMAND resource_cache_contract)
    set_tests_properties(hosted_resource_cache_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS resource cache reclaim: before=80 after=32 reclaimed=48 evictions=8")
    add_executable(recorder_ring_contract tests/recorder_ring_contract.c
        src/experimental/recorder_ring.c)
    target_include_directories(recorder_ring_contract PRIVATE src/experimental)
    add_test(NAME hosted_recorder_ring_contract COMMAND recorder_ring_contract)
    set_tests_properties(hosted_recorder_ring_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS recorder ring contract: capacity=4 frames=4 backpressure=1 fence_reused=4")
    add_executable(present_counters_contract tests/present_counters_contract.c
        src/experimental/present_counters.c)
    target_include_directories(present_counters_contract PRIVATE src/experimental)
    add_test(NAME hosted_present_counters_contract COMMAND present_counters_contract)
    set_tests_properties(hosted_present_counters_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS present counter correlation: frames=7 gaps=6 long_gaps=5 cpu_bound=2 gpu_bound=1 wait_bound=1 unexplained=1")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(readable_contract tests/readable_contract.c
            src/experimental/readable_linux.c)
        target_include_directories(readable_contract PRIVATE src/experimental)
        add_test(NAME hosted_readable_contract COMMAND readable_contract)
        set_tests_properties(hosted_readable_contract PROPERTIES TIMEOUT 15
            SKIP_RETURN_CODE 77)
    endif()
    add_executable(lazy_stack_contract tests/lazy_stack_contract.c
        src/experimental/lazy_stack.c)
    target_include_directories(lazy_stack_contract PRIVATE src/experimental)
    add_test(NAME hosted_lazy_stack_contract COMMAND lazy_stack_contract)
    set_tests_properties(hosted_lazy_stack_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS lazy stack contract: console_limit=67108864 initial=262144 threshold=33554432 lazy_64m=262144 lazy_touched=327680 eager_16m=16777216 rejected_256m=1")
    add_executable(pad_motion_contract tests/pad_motion_contract.c
        src/experimental/pad_motion.c)
    target_include_directories(pad_motion_contract PRIVATE src/experimental)
    add_test(NAME hosted_pad_motion_contract COMMAND pad_motion_contract)
    set_tests_properties(hosted_pad_motion_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pad motion and rumble contract: gyro_dps=2000 accel_g=4 disconnect_zero=1 rejected=1 rumble_ms=60")
    add_executable(pipeline_cache_file_contract tests/pipeline_cache_file_contract.c
        src/experimental/pipeline_cache_file.c)
    target_include_directories(pipeline_cache_file_contract PRIVATE src/experimental)
    add_test(NAME hosted_pipeline_cache_file_contract COMMAND pipeline_cache_file_contract)
    set_tests_properties(hosted_pipeline_cache_file_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pipeline cache artifact contract: header=56 blob=200 stale_build=1 stale_driver=1 stale_gpu=1 bad_magic=1 bad_blob=1 truncated=1")
    add_executable(module_symbols_contract tests/module_symbols_contract.c
        src/experimental/module_symbols.c)
    target_include_directories(module_symbols_contract PRIVATE src/experimental)
    add_test(NAME hosted_module_symbols_contract COMMAND module_symbols_contract)
    set_tests_properties(hosted_module_symbols_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS module symbol contract: exports=3 imports=4 resolved=3 weak_unresolved=1 duplicate=1 missing=1 type=1 self=1 invalid=1")
    add_executable(texture_cache_contract tests/texture_cache_contract.c
        src/experimental/texture_cache.c)
    target_include_directories(texture_cache_contract PRIVATE src/experimental)
    add_test(NAME hosted_texture_cache_contract COMMAND texture_cache_contract)
    set_tests_properties(hosted_texture_cache_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS texture cache contract: slots=4 rects=2 invalidated=2 evicted=3 dirty_merges=1 uploads=8")
    add_executable(profile_service_contract tests/profile_service_contract.c
        src/experimental/profile_service.c)
    target_include_directories(profile_service_contract PRIVATE src/experimental)
    add_test(NAME hosted_profile_service_contract COMMAND profile_service_contract)
    set_tests_properties(hosted_profile_service_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS profile service contract: profiles=4 texts=8 fallbacks=1 commits=1 cancels=1 rejected=[0-9]+")
    add_executable(av_sync_contract tests/av_sync_contract.c
        src/experimental/av_sync.c)
    target_include_directories(av_sync_contract PRIVATE src/experimental)
    add_test(NAME hosted_av_sync_contract COMMAND av_sync_contract)
    set_tests_properties(hosted_av_sync_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS av sync contract: frames=4 max_latency=7200 max_drift=100 late=1 drift_violations=2 full=1 rejected=[0-9]+")
    add_executable(module_manifest_contract tests/module_manifest_contract.c
        src/experimental/module_manifest.c)
    target_include_directories(module_manifest_contract PRIVATE src/experimental)
    add_test(NAME hosted_module_manifest_contract COMMAND module_manifest_contract)
    set_tests_properties(hosted_module_manifest_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS module manifest contract: modules=3 missing=1 hash=2 unexpected=1 version=1 build=1 duplicate=2 invalid=11 full=1")
    add_executable(pad_report_contract tests/pad_report_contract.c
        src/experimental/pad_report.c src/experimental/media_session.c)
    target_include_directories(pad_report_contract PRIVATE src/experimental)
    add_test(NAME hosted_pad_report_contract COMMAND pad_report_contract)
    set_tests_properties(hosted_pad_report_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pad report contract: decoded=11 rejected=4")
    add_executable(block_transfer_contract tests/block_transfer_contract.c src/experimental/block_transfer.c)
    target_include_directories(block_transfer_contract PRIVATE src/experimental)
    add_test(NAME hosted_block_transfer_contract COMMAND block_transfer_contract)
    add_executable(compressed_target_contract tests/compressed_target_contract.c
        src/experimental/compressed_target.c)
    target_include_directories(compressed_target_contract PRIVATE src/experimental)
    add_test(NAME hosted_compressed_target_contract COMMAND compressed_target_contract)
    set_tests_properties(hosted_compressed_target_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS compressed target contract: blocks=256 dirty=2 full=1 busy=2 rejected=16")
    add_executable(pipeline_cache_store_contract tests/pipeline_cache_store_contract.c
        src/experimental/pipeline_cache_store.c src/experimental/pipeline_cache_file.c)
    target_include_directories(pipeline_cache_store_contract PRIVATE src/experimental)
    add_test(NAME hosted_pipeline_cache_store_contract COMMAND pipeline_cache_store_contract)
    set_tests_properties(hosted_pipeline_cache_store_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pipeline cache store contract: failures=4 rejected=16 published=104")
    add_executable(nvn_texture_lifetime_contract tests/nvn_texture_lifetime_contract.c
        src/experimental/nvn_texture_lifetime.c)
    target_include_directories(nvn_texture_lifetime_contract PRIVATE src/experimental)
    add_test(NAME hosted_nvn_texture_lifetime_contract COMMAND nvn_texture_lifetime_contract)
    set_tests_properties(hosted_nvn_texture_lifetime_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS nvn texture lifetime contract: retired=4 destroyed=4 rejected=43")
    add_executable(gob_deswizzle_contract tests/gob_deswizzle_contract.c
        src/experimental/gob_deswizzle.c)
    target_include_directories(gob_deswizzle_contract PRIVATE src/experimental)
    add_test(NAME hosted_gob_deswizzle_contract COMMAND gob_deswizzle_contract)
    set_tests_properties(hosted_gob_deswizzle_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS gob deswizzle contract: cases=5 levels=35 strips=161 rejected=16")
    add_executable(linear_target_contract tests/linear_target_contract.c
        src/experimental/linear_target.c)
    target_include_directories(linear_target_contract PRIVATE src/experimental)
    add_test(NAME hosted_linear_target_contract COMMAND linear_target_contract)
    set_tests_properties(hosted_linear_target_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS linear target contract: cases=64 render_target_ignored=1 explicit_honored=1 rejected=12")
    add_executable(resident_writeback_contract tests/resident_writeback_contract.c
        src/experimental/resident_writeback.c)
    target_include_directories(resident_writeback_contract PRIVATE src/experimental)
    add_test(NAME hosted_resident_writeback_contract COMMAND resident_writeback_contract)
    set_tests_properties(hosted_resident_writeback_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS resident writeback contract: count=4100 coalesced=4094 ordered=4099 rejected=10")
    add_executable(descriptor_plan_contract tests/descriptor_plan_contract.c
        src/experimental/descriptor_plan.c)
    target_include_directories(descriptor_plan_contract PRIVATE src/experimental)
    add_test(NAME hosted_descriptor_plan_contract COMMAND descriptor_plan_contract)
    set_tests_properties(hosted_descriptor_plan_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS descriptor plan contract: cases=[0-9]+ regular=[0-9]+ deferred=[0-9]+ ignored=[0-9]+ rejected=3")
    add_executable(spirv_cache_contract tests/spirv_cache_contract.c
        src/experimental/spirv_cache.c)
    target_include_directories(spirv_cache_contract PRIVATE src/experimental)
    add_test(NAME hosted_spirv_cache_contract COMMAND spirv_cache_contract)
    set_tests_properties(hosted_spirv_cache_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS spirv cache framing contract: words=35 rejected=10 hashes=6")
    add_executable(save_atomic_contract tests/save_atomic_contract.c
        src/experimental/save_atomic.c)
    target_include_directories(save_atomic_contract PRIVATE src/experimental)
    add_test(NAME hosted_save_atomic_contract COMMAND save_atomic_contract)
    set_tests_properties(hosted_save_atomic_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS atomic save contract: failures=5 rejected=14 published=3")
    add_executable(save_recovery_contract tests/save_recovery_contract.c
        src/experimental/save_recovery.c)
    target_include_directories(save_recovery_contract PRIVATE src/experimental)
    add_test(NAME hosted_save_recovery_contract COMMAND save_recovery_contract)
    set_tests_properties(hosted_save_recovery_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS save recovery contract: snapshots=2 recovered=1 stale=1 committed=2 rejected=8")
    add_executable(profile_lock_contract tests/profile_lock_contract.c
        src/experimental/profile_lock.c)
    target_include_directories(profile_lock_contract PRIVATE src/experimental)
    add_test(NAME hosted_profile_lock_contract COMMAND profile_lock_contract)
    set_tests_properties(hosted_profile_lock_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS profile lock contract: profiles=8 aliases=1 busy=3 unavailable=1 forced=1 rejected=[0-9]+")
    add_executable(save_snapshot_contract tests/save_snapshot_contract.c
        src/experimental/save_snapshot.c)
    target_include_directories(save_snapshot_contract PRIVATE src/experimental)
    add_test(NAME hosted_save_snapshot_contract COMMAND save_snapshot_contract)
    set_tests_properties(hosted_save_snapshot_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS save snapshot contract: commits=2 backups=1 unchanged=3 rejected=10")
    add_executable(romfs_index_contract tests/romfs_index_contract.c
        src/experimental/romfs_index.c src/experimental/resource_cache.c)
    target_include_directories(romfs_index_contract PRIVATE src/experimental)
    add_test(NAME hosted_romfs_index_contract COMMAND romfs_index_contract)
    set_tests_properties(hosted_romfs_index_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS romfs index contract: files=3 rejected=20 stale=2 rebuilds=3")
    add_executable(staging_pressure_contract tests/staging_pressure_contract.c
        src/experimental/staging_pressure.c)
    target_include_directories(staging_pressure_contract PRIVATE src/experimental)
    add_test(NAME hosted_staging_pressure_contract COMMAND staging_pressure_contract)
    set_tests_properties(hosted_staging_pressure_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS staging pressure contract: ops=65 blocks=3 reclaimed=32 short_allocs=4 rejected=18")
    add_executable(menu_localization_contract tests/menu_localization_contract.c
        src/experimental/menu_localization.c)
    target_include_directories(menu_localization_contract PRIVATE src/experimental)
    add_test(NAME hosted_menu_localization_contract COMMAND menu_localization_contract)
    set_tests_properties(hosted_menu_localization_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS menu localization contract: entries=12 lookups=10 refreshes=9 fallbacks=1 rejected=20")
    add_executable(upload_lifecycle_contract tests/upload_lifecycle_contract.c
        src/experimental/upload_lifecycle.c)
    target_include_directories(upload_lifecycle_contract PRIVATE src/experimental)
    add_test(NAME hosted_upload_lifecycle_contract COMMAND upload_lifecycle_contract)
    set_tests_properties(hosted_upload_lifecycle_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS upload lifecycle contract: begins=8 marks=8 submits=6 faults=9 retired=1 freed=1 destroyed=1 rejected=16")
    add_executable(pipeline_state_cache_contract tests/pipeline_state_cache_contract.c
        src/experimental/pipeline_state_cache.c)
    target_include_directories(pipeline_state_cache_contract PRIVATE src/experimental)
    add_test(NAME hosted_pipeline_state_cache_contract COMMAND pipeline_state_cache_contract)
    set_tests_properties(hosted_pipeline_state_cache_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS pipeline state cache contract: sizes=2 slots=32 ways=4 hits=100001 misses=100004 inserts=100004 collisions=1 evictions=99972 rejected=2")
    add_executable(feedback_bounds_contract tests/feedback_bounds_contract.c
        src/experimental/feedback_bounds.c)
    target_include_directories(feedback_bounds_contract PRIVATE src/experimental)
    add_test(NAME hosted_feedback_bounds_contract COMMAND feedback_bounds_contract)
    set_tests_properties(hosted_feedback_bounds_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS feedback bounds contract: decoded=9 bounds=2 limits=3 indices=2 within=2 transforms=3 projections=1 blocks=1 appends=29 shared=20 rejected=21")
    add_executable(feedback_split_contract tests/feedback_split_contract.c
        src/experimental/feedback_split.c src/experimental/feedback_bounds.c)
    target_include_directories(feedback_split_contract PRIVATE src/experimental)
    if(UNIX)
        target_link_libraries(feedback_split_contract PRIVATE m)
        target_link_libraries(feedback_bounds_contract PRIVATE m)
    endif()
    add_test(NAME hosted_feedback_split_contract COMMAND feedback_split_contract)
    set_tests_properties(hosted_feedback_split_contract PROPERTIES TIMEOUT 15
        PASS_REGULAR_EXPRESSION "PASS feedback split contract: decoded=4 overlap_cases=312 layers=17 grid_runs=1000 runs=1000 rejected=15")
    foreach(target media_session_contract boot_checkpoint_contract
            pipeline_warmup_contract resource_cache_contract recorder_ring_contract
            present_counters_contract lazy_stack_contract pad_motion_contract
            pipeline_cache_file_contract module_symbols_contract
            texture_cache_contract profile_service_contract av_sync_contract
            module_manifest_contract pad_report_contract compressed_target_contract block_transfer_contract
            pipeline_cache_store_contract nvn_texture_lifetime_contract
            gob_deswizzle_contract linear_target_contract
            resident_writeback_contract descriptor_plan_contract
            spirv_cache_contract save_atomic_contract save_recovery_contract
            profile_lock_contract save_snapshot_contract romfs_index_contract
            staging_pressure_contract menu_localization_contract
            upload_lifecycle_contract pipeline_state_cache_contract
            feedback_bounds_contract feedback_split_contract)
        target_include_directories(${target} PRIVATE src)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    endforeach()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME hosted_media_session_contract COMMAND media_session_contract)
    add_test(NAME hosted_boot_session_contract COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_boot_session.py" "$<TARGET_FILE:boot_session_contract>"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_boot_checkpoints.py")
    set_tests_properties(hosted_boot_session_contract PROPERTIES TIMEOUT 120)
    add_test(NAME hosted_boot_checkpoint_contract COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_boot_checkpoint_contract.py"
        "$<TARGET_FILE:boot_checkpoint_contract>"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_boot_checkpoints.py")
    set_tests_properties(hosted_media_session_contract hosted_boot_checkpoint_contract PROPERTIES TIMEOUT 15)
    if(TOTK_LAB_NATIVE_CODECS)
        find_path(LAB_OPUS_INCLUDE_DIR opus/opus.h REQUIRED)
        find_path(LAB_VPX_INCLUDE_DIR vpx/vpx_decoder.h REQUIRED)
        find_library(LAB_OPUS_LIBRARY opus REQUIRED)
        find_library(LAB_VPX_LIBRARY vpx REQUIRED)
        add_library(lab_codec_fixture STATIC tests/codec_fixture.c src/experimental/codec_session.c
            src/experimental/audio_grain.c src/experimental/media_pcm.c src/experimental/media_session.c)
        target_include_directories(lab_codec_fixture PUBLIC src/experimental)
        target_include_directories(lab_codec_fixture SYSTEM PRIVATE "${LAB_OPUS_INCLUDE_DIR}" "${LAB_VPX_INCLUDE_DIR}")
        target_compile_options(lab_codec_fixture PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(lab_codec_fixture PRIVATE "${LAB_OPUS_LIBRARY}" "${LAB_VPX_LIBRARY}")
        add_executable(codec_contract tests/codec_contract.c)
        target_link_libraries(codec_contract PRIVATE lab_codec_fixture)
        add_test(NAME hosted_media_native_contract COMMAND codec_contract)
        set_tests_properties(hosted_media_native_contract PROPERTIES TIMEOUT 30)
    endif()
    if(TOTK_LAB_HOST_MEDIA_CODECS)
        find_program(LAB_FFMPEG ffmpeg REQUIRED)
        find_program(LAB_FFPROBE ffprobe REQUIRED)
        add_test(NAME hosted_media_codec_contract COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_media_codec_contract.py"
            "${LAB_FFMPEG}" "${LAB_FFPROBE}" "$<TARGET_FILE:media_session_contract>")
        set_tests_properties(hosted_media_codec_contract PROPERTIES TIMEOUT 25)
    endif()
endif()

if((TOTK_LAB_HOST_VULKAN AND NOT TOTK_LAB_PS4) OR (TOTK_LAB_PS4_VULKAN AND TOTK_LAB_PS4))
    find_program(LAB_GLSLANG_VALIDATOR glslangValidator REQUIRED)
    set(draw_probe_shaders)
    foreach(stage vert frag comp)
        set(shader "${CMAKE_CURRENT_SOURCE_DIR}/tests/shaders/draw_probe.${stage}")
        set(header "${CMAKE_CURRENT_BINARY_DIR}/draw_probe_${stage}.h")
        add_custom_command(OUTPUT "${header}"
            COMMAND "${LAB_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1 --spirv-val
                --vn lab_probe_${stage} -o "${header}" "${shader}"
            DEPENDS "${shader}" VERBATIM)
        list(APPEND draw_probe_shaders "${header}")
    endforeach()
    set(tex_shader "${CMAKE_CURRENT_SOURCE_DIR}/tests/shaders/draw_probe_tex.comp")
    set(tex_header "${CMAKE_CURRENT_BINARY_DIR}/draw_probe_tex.h")
    add_custom_command(OUTPUT "${tex_header}"
        COMMAND "${LAB_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1 --spirv-val
            --vn lab_probe_tex -o "${tex_header}" "${tex_shader}"
        DEPENDS "${tex_shader}" VERBATIM)
    list(APPEND draw_probe_shaders "${tex_header}")
    set(block_shader "${CMAKE_CURRENT_SOURCE_DIR}/tests/shaders/draw_probe_block.frag")
    set(block_header "${CMAKE_CURRENT_BINARY_DIR}/draw_probe_block.h")
    add_custom_command(OUTPUT "${block_header}"
        COMMAND "${LAB_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1 --spirv-val
            --vn lab_probe_block -o "${block_header}" "${block_shader}"
        DEPENDS "${block_shader}" VERBATIM)
    list(APPEND draw_probe_shaders "${block_header}")
    add_custom_target(draw_probe_shaders DEPENDS ${draw_probe_shaders})
    add_executable(vulkan_draw_probe tests/vulkan_draw_probe.c
        src/experimental/pipeline_warmup.c src/experimental/recorder_ring.c)
    set(draw_probe_targets vulkan_draw_probe)
    if(TOTK_LAB_PS4)
        set_property(SOURCE "${PS4_KIT}/gpu/ps4_vk_wsi.cpp" APPEND PROPERTY
            COMPILE_OPTIONS "-Wno-missing-field-initializers")
        target_compile_definitions(vulkan_draw_probe PRIVATE LAB_KIT_VULKAN)
        ps4_kit_app(vulkan_draw_probe)
        ps4_kit_link_mesa(vulkan_draw_probe)
        target_link_options(vulkan_draw_probe PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    else()
        find_package(Vulkan 1.1 REQUIRED)
        find_package(Threads REQUIRED)
        if(LAB_VMA_HEADER_DIR)
            if(NOT EXISTS "${TOTK_PC_SOURCE}/runtime/nvn_tex.c" OR
               NOT EXISTS "${TOTK_PC_SOURCE}/runtime/tex_deswizzle.c" OR
               NOT EXISTS "${TOTK_PC_SOURCE}/runtime/nvn_api_obj.c")
                message(FATAL_ERROR "The NVN texture probe requires TOTK_PC_SOURCE")
            endif()
            set(vma_header "${LAB_VMA_HEADER_DIR}/vk_mem_alloc.h")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${vma_header}")
            file(SHA256 "${vma_header}" vma_sha256)
            if(NOT vma_sha256 STREQUAL "8487b7995ad3b263eb73bc5b9a77d71aa69b6bef5d58a715c02d2663afd81f1a")
                message(FATAL_ERROR "The NVN texture probe requires the pinned VMA 3.4.0 header")
            endif()
            # Retain only the frontend entry points exercised by the fixture.
            set_property(SOURCE "${TOTK_PC_SOURCE}/runtime/nvn_api_obj.c" APPEND PROPERTY
                COMPILE_OPTIONS -ffunction-sections -fdata-sections
                -include "${CMAKE_CURRENT_SOURCE_DIR}/tests/vulkan_nvn_frontend_prefix.h")
            # Clang 18 diagnoses boolean bitwise expressions in the pinned SIMD header.
            set_property(SOURCE "${TOTK_PC_SOURCE}/runtime/tex_deswizzle.c" APPEND PROPERTY
                COMPILE_OPTIONS "$<$<COMPILE_LANG_AND_ID:C,Clang,AppleClang>:-Wno-bitwise-instead-of-logical>")
        endif()
        add_executable(vulkan_draw_kit_contract tests/vulkan_draw_probe.c
            tests/vulkan_kit_host_loader.c src/experimental/pipeline_warmup.c
            src/experimental/recorder_ring.c)
        target_compile_definitions(vulkan_draw_kit_contract PRIVATE LAB_KIT_VULKAN)
        list(APPEND draw_probe_targets vulkan_draw_kit_contract)
        foreach(target IN LISTS draw_probe_targets)
            target_link_libraries(${target} PRIVATE Vulkan::Vulkan Threads::Threads)
            if(TOTK_LAB_NATIVE_CODECS)
                target_link_libraries(${target} PRIVATE lab_codec_fixture)
                target_compile_definitions(${target} PRIVATE LAB_VIDEO_REPLAY)
            endif()
            target_compile_definitions(${target} PRIVATE LAB_HOST_REPLAY_THREADS LAB_HOST_PIPELINE_CACHE)
            target_sources(${target} PRIVATE src/experimental/pipeline_cache_file.c
                src/experimental/romfs_index.c src/experimental/resource_cache.c)
            if(EXISTS "${TOTK_PC_SOURCE}/runtime/platform/platform.h")
                target_compile_definitions(${target} PRIVATE LAB_PERSISTENT_PIPELINE_CACHE)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
                target_sources(${target} PRIVATE src/platform/file_atomic_posix.c
                    src/platform/process_posix.c src/platform/thread_identity_posix.c)
            endif()
            if(LAB_VMA_HEADER_DIR)
                target_sources(${target} PRIVATE tests/vulkan_nvn_texture.c
                    "${TOTK_PC_SOURCE}/runtime/nvn_api_obj.c"
                    "${TOTK_PC_SOURCE}/runtime/nvn_tex.c" "${TOTK_PC_SOURCE}/runtime/tex_deswizzle.c")
                target_link_options(${target} PRIVATE -Wl,--gc-sections)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime" "${LAB_VMA_HEADER_DIR}")
                target_compile_definitions(${target} PRIVATE LAB_PINNED_NVN_TEXTURE)
            endif()
            add_test(NAME hosted_${target} COMMAND ${target})
            set_tests_properties(hosted_${target} PROPERTIES TIMEOUT 45)
        endforeach()
    endif()
    foreach(target IN LISTS draw_probe_targets)
        target_sources(${target} PRIVATE src/experimental/texture_cache.c src/experimental/block_transfer.c
            src/experimental/staging_pressure.c src/experimental/upload_lifecycle.c
            src/probe_log.c)
        target_include_directories(${target} PRIVATE src)
        add_dependencies(${target} draw_probe_shaders)
        target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" src/experimental)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
            -march=btver2 -mno-avx2 -mno-fma)
    endforeach()
    add_executable(vulkan_present_probe tests/vulkan_present_probe.cpp src/probe_log.c
        src/experimental/present_counters.c)
    target_include_directories(vulkan_present_probe PRIVATE src src/experimental)
    target_compile_features(vulkan_present_probe PRIVATE cxx_std_17)
    target_compile_options(vulkan_present_probe PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)
    if(TOTK_LAB_PS4)
        target_compile_definitions(vulkan_present_probe PRIVATE LAB_KIT_VULKAN)
        ps4_kit_app(vulkan_present_probe)
        ps4_kit_link_mesa(vulkan_present_probe)
        # Keep link order and target-specific differences in the private inventory.
        set(graphics_inputs "${LAB_GLSLANG_VALIDATOR}\n${PS4_MESA_SRC}/include\n")
        foreach(probe vulkan_draw_probe vulkan_present_probe)
            get_target_property(probe_libs ${probe} LINK_LIBRARIES)
            string(APPEND graphics_inputs "[${probe}]\n")
            foreach(lib IN LISTS probe_libs)
                if(IS_ABSOLUTE "${lib}" AND lib MATCHES "[.]a$")
                    string(APPEND graphics_inputs "${lib}\n")
                endif()
            endforeach()
        endforeach()
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/graphics-inputs.txt" "${graphics_inputs}")
        target_link_options(vulkan_present_probe PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    else()
        target_link_libraries(vulkan_present_probe PRIVATE Vulkan::Vulkan)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME hosted_vulkan_present_probe COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_videoout_trace.py" $<TARGET_FILE:vulkan_present_probe>)
        set_tests_properties(hosted_vulkan_present_probe PROPERTIES TIMEOUT 45)
    endif()
endif()

if(TOTK_PC_SOURCE)
    if(NOT EXISTS "${TOTK_PC_SOURCE}/runtime/platform/platform.h")
        message(FATAL_ERROR "TOTK_PC_SOURCE must contain the pinned PC runtime")
    endif()
    # Console check for the save-rename candidate; see docs/RUNTIME-FS-HOST.md.
    set(rename_probe_sources src/rename_probe.c src/diagnostic_journal.c
        src/platform/fs_query_posix.c src/platform/file_posix.c)
    set(rename_probe_targets totk_lab_rename_probe)
    add_executable(totk_lab_rename_probe ${rename_probe_sources})
    if(TOTK_LAB_PS4)
        target_compile_definitions(totk_lab_rename_probe PRIVATE TOTK_LAB_PS4=1)
        ps4_kit_app(totk_lab_rename_probe)
        target_link_options(totk_lab_rename_probe PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    else()
        foreach(target rename_probe_fault_contract rename_probe_seek_contract)
            list(APPEND rename_probe_targets ${target})
            add_executable(${target} ${rename_probe_sources} tests/rename_probe_fault.c)
            target_link_options(${target} PRIVATE -Wl,--wrap=fsync -Wl,--wrap=stat)
        endforeach()
        target_compile_definitions(rename_probe_seek_contract PRIVATE LAB_FILE_SIZE_SEEK)
        target_link_options(rename_probe_seek_contract PRIVATE -Wl,--wrap=fstat -Wl,--wrap=fstatat -Wl,--wrap=mmap)
        foreach(case "totk_lab_rename_probe;rename_probe;0;1;none"
                     "rename_probe_fault_contract;rename_probe_no_dirsync;1;0;dirsync"
                     "rename_probe_fault_contract;rename_probe_bad_moved_size;1;0;size"
                     "rename_probe_seek_contract;rename_probe_seek_moved_size;0;1;size")
            list(GET case 0 target)
            list(GET case 1 name)
            list(GET case 2 status)
            list(GET case 3 usable)
            list(GET case 4 fault)
            add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} -DPROBE=$<TARGET_FILE:${target}>
                -DDIR=${CMAKE_CURRENT_BINARY_DIR}/${name}-fixture -DSTATUS=${status} -DUSABLE=${usable}
                -DFAULT=${fault}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_rename_probe.cmake)
            set_tests_properties(${name} PROPERTIES TIMEOUT 30)
        endforeach()
    endif()
    foreach(target ${rename_probe_targets})
        target_compile_definitions(${target} PRIVATE LAB_FS_RENAME_SERIALIZED)
        target_include_directories(${target} PRIVATE src "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    endforeach()

    add_executable(platform_contract tests/platform_contract.c src/platform/time_posix.c)
    add_executable(clock_conversion_contract tests/clock_conversion_contract.c src/platform/clock_posix.c)
    add_executable(process_service_contract tests/process_service_contract.c src/platform/process_posix.c
        src/platform/temp_posix.c)
    target_include_directories(process_service_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(process_service_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    target_include_directories(clock_conversion_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(clock_conversion_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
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
    add_executable(vm_contract tests/vm_contract.c src/platform/lab_vm.c)
    target_include_directories(vm_contract PRIVATE src)
    target_compile_options(vm_contract PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma)

    # One console-oriented runner reuses the original suites without duplicating
    # test bodies. Renaming is private to each object target, not global macros.
    add_executable(totk_lab_diagnostic src/diagnostic.cpp src/diagnostic_journal.c
        src/platform/alloc_posix.c src/platform/event.c src/platform/sync_posix.c
        src/platform/thread_posix.c src/platform/time_posix.c src/platform/lab_vm.c
        src/platform/lab_guest_memory.c src/platform/rmutex_posix.c)
    target_compile_features(totk_lab_diagnostic PRIVATE cxx_std_17)
    target_include_directories(totk_lab_diagnostic PRIVATE
        "${TOTK_PC_SOURCE}/runtime/platform" src)
    target_compile_options(totk_lab_diagnostic PRIVATE -Wall -Wextra -Werror
        -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
    if(TOTK_LAB_PS4)
        target_sources(totk_lab_diagnostic PRIVATE src/diagnostic_screen_ps4.cpp)
        target_link_libraries(totk_lab_diagnostic PRIVATE -lSceVideoOut)
    endif()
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
    add_executable(thread_identity_contract tests/thread_identity_contract.c src/platform/thread_identity_posix.c)
    target_include_directories(thread_identity_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(thread_identity_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    # Experimental fibers stay out of the production adapter archive until
    # stack-growth, migration and interruption interactions are validated.
    add_executable(fiber_contract tests/fiber_contract.c tests/fiber_abi_x86_64.S src/experimental/fiber_posix.c
        src/experimental/fiber_switch_x86_64.S src/platform/thread_identity_posix.c
        src/experimental/intr_posix.c src/platform/time_posix.c src/experimental/native_vm16.c)
    target_include_directories(fiber_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_include_directories(fiber_contract PRIVATE src/experimental)
    target_compile_options(fiber_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(fiber_tsan_contract tests/fiber_tsan_contract.c tests/fiber_abi_x86_64.S
        src/experimental/fiber_posix.c src/experimental/fiber_switch_x86_64.S
        src/platform/thread_identity_posix.c)
    target_include_directories(fiber_tsan_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
    target_compile_options(fiber_tsan_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(signal_context_contract tests/signal_context_contract.c)
    target_compile_options(signal_context_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(intr_contract tests/intr_contract.c tests/intr_redirect_x86_64.S src/experimental/intr_posix.c
        src/platform/time_posix.c src/platform/thread_identity_posix.c)
    target_include_directories(intr_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_options(intr_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_vm16_contract tests/native_vm16_contract.c src/experimental/native_vm16.c
        src/experimental/native_image16.c src/experimental/native_layout16.c)
    target_include_directories(native_vm16_contract PRIVATE src/experimental)
    target_compile_options(native_vm16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_vm16_epoch_contract tests/native_vm16_epoch_contract.c
        src/experimental/native_vm16.c src/experimental/vm_epoch.c)
    target_include_directories(native_vm16_epoch_contract PRIVATE src/experimental)
    target_compile_options(native_vm16_epoch_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_vm16_bench tests/native_vm16_bench.c src/experimental/native_vm16.c)
    target_include_directories(native_vm16_bench PRIVATE src/experimental)
    target_compile_options(native_vm16_bench PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_layout16_contract tests/native_layout16_contract.c src/experimental/native_layout16.c)
    target_include_directories(native_layout16_contract PRIVATE src/experimental)
    target_compile_options(native_layout16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_dirty16_contract tests/native_dirty16_contract.c src/experimental/native_dirty16.c)
    target_include_directories(native_dirty16_contract PRIVATE src/experimental)
    target_compile_options(native_dirty16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_vm16_dispatch_contract tests/native_vm16_dispatch_contract.c
        src/experimental/native_vm16.c src/experimental/vm_epoch.c)
    target_include_directories(native_vm16_dispatch_contract PRIVATE src/experimental)
    target_compile_options(native_vm16_dispatch_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_dispatch16_contract tests/native_dispatch16_contract.c
        src/experimental/native_dispatch16.c src/experimental/native_vm16.c src/experimental/vm_epoch.c)
    target_include_directories(native_dispatch16_contract PRIVATE src/experimental)
    target_compile_options(native_dispatch16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_patch16_contract tests/native_patch16_contract.c
        src/experimental/native_patch16.c src/experimental/native_vm16.c src/experimental/vm_epoch.c)
    target_include_directories(native_patch16_contract PRIVATE src/experimental)
    target_compile_options(native_patch16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    add_executable(native_image16_contract tests/native_image16_contract.c src/experimental/native_image16.c
        src/experimental/native_layout16.c src/experimental/native_vm16.c)
    target_include_directories(native_image16_contract PRIVATE src/experimental)
    target_compile_options(native_image16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    # Separate opt-in hardware runner; never part of the basic package.
    add_executable(totk_lab_native_diagnostic src/native_diagnostic.cpp src/diagnostic_journal.c
        ${native_texture_sources} ${media_playback_sources} src/experimental/native_image16.c
        src/platform/process_posix.c src/platform/file_atomic_posix.c
        src/platform/identity_posix.c src/platform/clock_posix.c src/platform/temp_posix.c
        src/experimental/native_layout16.c src/experimental/fiber_posix.c
        src/experimental/fiber_switch_x86_64.S src/experimental/intr_posix.c
        src/platform/time_posix.c src/platform/thread_identity_posix.c tests/fiber_abi_x86_64.S)
    target_include_directories(totk_lab_native_diagnostic PRIVATE src src/experimental "${TOTK_PC_SOURCE}/runtime/platform")
    target_compile_features(totk_lab_native_diagnostic PRIVATE cxx_std_17)
    target_compile_options(totk_lab_native_diagnostic PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
    foreach(pair native_vm16 native_image16 fiber thread_identity native_vm16_epoch
            native_vm16_dispatch native_texture16 media_playback native_recovery native_services)
        set(candidate_source tests/${pair}_contract.c)
        set(candidate_entry lab_${pair}_test)
        add_library(native_diagnostic_${pair} OBJECT ${candidate_source})
        target_compile_definitions(native_diagnostic_${pair} PRIVATE main=${candidate_entry})
        target_include_directories(native_diagnostic_${pair} PRIVATE src/experimental "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(native_diagnostic_${pair} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_sources(totk_lab_native_diagnostic PRIVATE $<TARGET_OBJECTS:native_diagnostic_${pair}>)
    endforeach()
    if(TOTK_LAB_PS4)
        target_compile_definitions(totk_lab_native_diagnostic PRIVATE TOTK_LAB_PS4=1)
        target_sources(totk_lab_native_diagnostic PRIVATE src/diagnostic_screen_ps4.cpp)
        target_link_libraries(totk_lab_native_diagnostic PRIVATE -lSceVideoOut)
        ps4_kit_app(totk_lab_native_diagnostic)
        target_link_options(totk_lab_native_diagnostic PRIVATE --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
    else()
        find_package(Threads REQUIRED)
        target_link_libraries(totk_lab_native_diagnostic PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
        add_executable(identity_orbis_contract tests/identity_orbis_contract.c src/platform/identity_posix.c
            src/platform/process_posix.c)
        target_include_directories(identity_orbis_contract PRIVATE src/platform "${TOTK_PC_SOURCE}/runtime/platform")
        # Match the PS4 toolchain feature macro under the same warnings-as-errors policy.
        target_compile_definitions(identity_orbis_contract PRIVATE _GNU_SOURCE=1 LAB_ORBIS_IDENTITY_TEST LAB_KIT_ENTROPY_TEST)
        target_compile_options(identity_orbis_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        add_test(NAME hosted_identity_orbis_contract COMMAND identity_orbis_contract)
        add_test(NAME experimental_native_diagnostic COMMAND totk_lab_native_diagnostic)
        set_tests_properties(experimental_native_diagnostic PROPERTIES TIMEOUT 150)
    endif()
    if(TOTK_LAB_PS4)
        ps4_kit_app(native_image16_contract)
        target_link_options(native_image16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_dispatch16_contract)
        target_link_options(native_dispatch16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_patch16_contract)
        target_link_options(native_patch16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(clock_conversion_contract)
        ps4_kit_app(process_service_contract)
        target_link_options(process_service_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        target_link_options(clock_conversion_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_vm16_dispatch_contract)
        target_link_options(native_vm16_dispatch_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_dirty16_contract)
        target_link_options(native_dirty16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_layout16_contract)
        target_link_options(native_layout16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_vm16_bench)
        target_link_options(native_vm16_bench PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_vm16_epoch_contract)
        target_link_options(native_vm16_epoch_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(native_vm16_contract)
        target_link_options(native_vm16_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        ps4_kit_app(thread_identity_contract)
        ps4_kit_app(fiber_contract)
        ps4_kit_app(fiber_tsan_contract)
        ps4_kit_app(signal_context_contract)
        ps4_kit_app(intr_contract)
        target_link_options(intr_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        target_link_options(signal_context_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        target_link_options(fiber_tsan_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        target_link_options(fiber_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        target_link_options(thread_identity_contract PRIVATE
            --undefined=getaddrinfo --undefined=fstatvfs --undefined=statvfs)
        # Compile every current adapter against the real SDK, including the
        # read-only file subset whose synthetic fixtures are host-only.
        # An archive is not a runtime link or an executable correctness test.
        add_library(ps4_adapter_compile STATIC src/platform/alloc_posix.c
            src/platform/event.c src/platform/file_posix.c src/platform/sync_posix.c
            src/platform/thread_posix.c src/platform/time_posix.c src/platform/lab_vm.c
            src/platform/lab_guest_memory.c src/platform/lab_stream.c src/platform/lab_io_queue.c
            src/platform/rmutex_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/fs_query_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/clock_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/process_posix.c src/platform/temp_posix.c
            src/platform/desktop_unsupported.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/file_atomic_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/path_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/append_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/memory_alloc_posix.c)
        target_sources(ps4_adapter_compile PRIVATE src/platform/thread_identity_posix.c src/platform/identity_posix.c)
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
    else()
        find_package(Threads REQUIRED)
        add_test(NAME experimental_native_image16_contract COMMAND native_image16_contract)
        set_tests_properties(experimental_native_image16_contract PROPERTIES TIMEOUT 30)
        if(TOTK_LAB_HOST_ZSTD)
            find_path(LAB_ZSTD_INCLUDE_DIR zstd.h REQUIRED)
            find_library(LAB_ZSTD_LIBRARY zstd REQUIRED)
            add_executable(native_zstd16_contract tests/native_zstd16_contract.c
                src/experimental/native_zstd16.c src/experimental/native_image16.c
                src/experimental/native_layout16.c src/experimental/native_vm16.c
                src/platform/file_posix.c)
            target_include_directories(native_zstd16_contract PRIVATE
                src src/experimental "${TOTK_PC_SOURCE}/runtime/platform" "${LAB_ZSTD_INCLUDE_DIR}")
            target_link_libraries(native_zstd16_contract PRIVATE "${LAB_ZSTD_LIBRARY}")
            target_link_options(native_zstd16_contract PRIVATE -Wl,--wrap=plat_file_pread)
            target_compile_options(native_zstd16_contract PRIVATE
                -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            add_test(NAME experimental_native_zstd16_contract COMMAND native_zstd16_contract)
            set_tests_properties(experimental_native_zstd16_contract PROPERTIES TIMEOUT 30)
        endif()
        add_executable(native_image16_failure_contract tests/native_image16_failure_contract.c
            src/experimental/native_image16.c src/experimental/native_layout16.c src/experimental/native_vm16.c)
        target_include_directories(native_image16_failure_contract PRIVATE src/experimental)
        target_compile_options(native_image16_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        foreach(symbol lab_vm16_reserve lab_vm16_commit lab_vm16_protect lab_vm16_free)
            target_link_options(native_image16_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        add_test(NAME experimental_native_image16_failure_contract COMMAND native_image16_failure_contract)
        set_tests_properties(experimental_native_image16_failure_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(native_dispatch16_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_native_dispatch16_contract COMMAND native_dispatch16_contract)
        set_tests_properties(experimental_native_dispatch16_contract PROPERTIES TIMEOUT 45)
        add_executable(native_dispatch16_failure_contract tests/native_dispatch16_failure_contract.c
            src/experimental/native_dispatch16.c src/experimental/native_vm16.c src/experimental/vm_epoch.c)
        target_include_directories(native_dispatch16_failure_contract PRIVATE src/experimental)
        target_compile_options(native_dispatch16_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(native_dispatch16_failure_contract PRIVATE Threads::Threads)
        target_link_options(native_dispatch16_failure_contract PRIVATE -Wl,--wrap=lab_vm16_protect)
        add_test(NAME experimental_native_dispatch16_failure_contract COMMAND native_dispatch16_failure_contract)
        set_tests_properties(experimental_native_dispatch16_failure_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(native_patch16_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_native_patch16_contract COMMAND native_patch16_contract)
        set_tests_properties(experimental_native_patch16_contract PROPERTIES TIMEOUT 45)
        add_executable(native_patch16_failure_contract tests/native_patch16_failure_contract.c
            src/experimental/native_patch16.c src/experimental/native_vm16.c src/experimental/vm_epoch.c)
        target_include_directories(native_patch16_failure_contract PRIVATE src/experimental)
        target_compile_options(native_patch16_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(native_patch16_failure_contract PRIVATE Threads::Threads)
        target_link_options(native_patch16_failure_contract PRIVATE -Wl,--wrap=lab_vm16_protect)
        add_test(NAME experimental_native_patch16_failure_contract COMMAND native_patch16_failure_contract)
        set_tests_properties(experimental_native_patch16_failure_contract PROPERTIES TIMEOUT 30)
        add_executable(desktop_unsupported_contract tests/desktop_unsupported_contract.c
            src/platform/desktop_unsupported.c)
        target_include_directories(desktop_unsupported_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(desktop_unsupported_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        add_test(NAME upstream_desktop_unsupported_contract COMMAND desktop_unsupported_contract)
        add_test(NAME upstream_clock_conversion_contract COMMAND clock_conversion_contract)
        add_test(NAME upstream_process_service_contract COMMAND process_service_contract)
        add_executable(process_service_temp_root_contract tests/process_service_contract.c
            src/platform/process_posix.c src/platform/temp_posix.c)
        target_include_directories(process_service_temp_root_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(process_service_temp_root_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_compile_definitions(process_service_temp_root_contract PRIVATE LAB_TEMP_ROOT="temp-root-fixture")
        add_test(NAME upstream_process_service_temp_root_contract COMMAND process_service_temp_root_contract)
        add_executable(clock_failure_contract tests/clock_failure_contract.c src/platform/clock_posix.c)
        target_include_directories(clock_failure_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(clock_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_options(clock_failure_contract PRIVATE -Wl,--wrap=clock_gettime)
        add_test(NAME upstream_clock_failure_contract COMMAND clock_failure_contract)
        add_executable(fs_mutation_contract tests/fs_mutation_contract.c
            src/platform/fs_query_posix.c src/platform/file_posix.c)
        target_include_directories(fs_mutation_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(fs_mutation_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        add_test(NAME upstream_fs_mutation_contract COMMAND fs_mutation_contract)
        add_executable(fs_mutation_failure_contract tests/fs_mutation_failure_contract.c
            src/platform/fs_query_posix.c src/platform/file_posix.c)
        target_include_directories(fs_mutation_failure_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(fs_mutation_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_options(fs_mutation_failure_contract PRIVATE -Wl,--wrap=fsync -Wl,--wrap=write)
        add_test(NAME upstream_fs_mutation_failure_contract COMMAND fs_mutation_failure_contract)
        foreach(target file_atomic_contract file_atomic_failure_contract)
            add_executable(${target} tests/${target}.c src/platform/file_atomic_posix.c
                src/platform/process_posix.c src/platform/thread_identity_posix.c)
            target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            target_link_libraries(${target} PRIVATE Threads::Threads)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 60)
        endforeach()
        target_link_options(file_atomic_failure_contract PRIVATE -Wl,--wrap=write -Wl,--wrap=fsync -Wl,--wrap=renameat)
        foreach(target path_service_contract path_failure_contract)
            add_executable(${target} tests/${target}.c src/platform/path_posix.c)
            target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 30)
        endforeach()
        target_link_options(path_failure_contract PRIVATE -Wl,--wrap=fdopendir -Wl,--wrap=readdir
            -Wl,--wrap=fstatat -Wl,--wrap=closedir -Wl,--wrap=getcwd -Wl,--wrap=mkdirat)
        foreach(target append_contract append_failure_contract)
            add_executable(${target} tests/${target}.c src/platform/append_posix.c)
            target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            target_link_libraries(${target} PRIVATE Threads::Threads)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 30)
        endforeach()
        target_link_options(append_failure_contract PRIVATE -Wl,--wrap=write -Wl,--wrap=open -Wl,--wrap=ftruncate)
        foreach(target file_map_contract file_map_failure_contract)
            add_executable(${target} tests/${target}.c src/platform/file_posix.c)
            target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            add_test(NAME upstream_${target} COMMAND ${target})
            set_tests_properties(upstream_${target} PROPERTIES TIMEOUT 30)
        endforeach()
        target_link_options(file_map_failure_contract PRIVATE -Wl,--wrap=fstat -Wl,--wrap=mmap)
        target_sources(file_map_contract PRIVATE src/platform/file_atomic_posix.c
            src/platform/process_posix.c src/platform/thread_identity_posix.c)
        target_link_libraries(file_map_contract PRIVATE Threads::Threads)
        target_link_libraries(native_vm16_dispatch_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_native_vm16_dispatch_contract COMMAND native_vm16_dispatch_contract)
        set_tests_properties(experimental_native_vm16_dispatch_contract PROPERTIES TIMEOUT 45)
        add_test(NAME experimental_native_layout16_contract COMMAND native_layout16_contract)
        set_tests_properties(experimental_native_layout16_contract PROPERTIES TIMEOUT 30)
        add_test(NAME experimental_native_dirty16_contract COMMAND native_dirty16_contract)
        set_tests_properties(experimental_native_dirty16_contract PROPERTIES TIMEOUT 30)
        # Same-source baseline used only by the hosted paired cost workflow.
        add_executable(native_vm16_bench_baseline tests/native_vm16_bench.c src/experimental/native_vm16.c)
        target_include_directories(native_vm16_bench_baseline PRIVATE src/experimental)
        target_compile_definitions(native_vm16_bench_baseline PRIVATE LAB_VM16_SINGLE_PAGE_RESET=1)
        target_compile_options(native_vm16_bench_baseline PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(native_vm16_contract PRIVATE Threads::Threads)
        target_link_libraries(native_vm16_epoch_contract PRIVATE Threads::Threads)
        add_executable(vm_epoch_contract tests/vm_epoch_contract.c src/experimental/vm_epoch.c)
        target_include_directories(vm_epoch_contract PRIVATE src/experimental)
        target_compile_options(vm_epoch_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(vm_epoch_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_vm_epoch_contract COMMAND vm_epoch_contract)
        set_tests_properties(experimental_vm_epoch_contract PROPERTIES TIMEOUT 45)
        add_executable(vm_epoch_failure_contract tests/vm_epoch_failure_contract.c src/experimental/vm_epoch.c)
        target_include_directories(vm_epoch_failure_contract PRIVATE src/experimental)
        target_compile_options(vm_epoch_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(vm_epoch_failure_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_vm_epoch_failure_contract COMMAND vm_epoch_failure_contract)
        set_tests_properties(experimental_vm_epoch_failure_contract PROPERTIES TIMEOUT 30)
        add_test(NAME experimental_native_vm16_epoch_contract COMMAND native_vm16_epoch_contract)
        set_tests_properties(experimental_native_vm16_epoch_contract PROPERTIES TIMEOUT 45)
        add_executable(native_vm16_io_contract tests/native_vm16_io_contract.c
            src/experimental/native_vm16.c src/experimental/vm_epoch.c src/experimental/native_dirty16.c src/experimental/native_invalidate16.c
            src/experimental/native_io16.c src/platform/file_posix.c)
        target_include_directories(native_vm16_io_contract PRIVATE src/experimental "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(native_vm16_io_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(native_vm16_io_contract PRIVATE Threads::Threads)
        target_link_options(native_vm16_io_contract PRIVATE -Wl,--wrap=pread)
        add_test(NAME experimental_native_vm16_io_contract COMMAND native_vm16_io_contract)
        set_tests_properties(experimental_native_vm16_io_contract PROPERTIES TIMEOUT 30)
        add_executable(native_io_queue16_contract tests/native_io_queue16_contract.c
            src/experimental/native_io_queue16.c src/experimental/native_vm16.c
            src/experimental/native_image16.c src/experimental/native_layout16.c
            src/experimental/vm_epoch.c src/experimental/native_dirty16.c src/experimental/native_invalidate16.c
            src/platform/file_posix.c src/platform/time_posix.c)
        target_include_directories(native_io_queue16_contract PRIVATE src/experimental "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(native_io_queue16_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(native_io_queue16_contract PRIVATE Threads::Threads)
        target_link_options(native_io_queue16_contract PRIVATE -Wl,--wrap=plat_file_pread)
        add_test(NAME experimental_native_io_queue16_contract COMMAND native_io_queue16_contract)
        set_tests_properties(experimental_native_io_queue16_contract PROPERTIES TIMEOUT 45)
        add_test(NAME experimental_native_vm16_contract COMMAND native_vm16_contract)
        set_tests_properties(experimental_native_vm16_contract PROPERTIES TIMEOUT 30)
        foreach(suite fault_control failure_contract)
            add_executable(native_vm16_${suite} tests/native_vm16_${suite}.c src/experimental/native_vm16.c)
            target_include_directories(native_vm16_${suite} PRIVATE src/experimental)
            target_compile_options(native_vm16_${suite} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            add_test(NAME experimental_native_vm16_${suite} COMMAND native_vm16_${suite})
            set_tests_properties(experimental_native_vm16_${suite} PROPERTIES TIMEOUT 30)
        endforeach()
        foreach(symbol calloc mmap munmap mprotect)
            target_link_options(native_vm16_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        target_link_libraries(thread_identity_contract PRIVATE Threads::Threads)
        target_link_libraries(fiber_contract PRIVATE Threads::Threads)
        target_link_libraries(fiber_tsan_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_fiber_tsan_contract COMMAND fiber_tsan_contract)
        set_tests_properties(experimental_fiber_tsan_contract PROPERTIES TIMEOUT 45)
        add_executable(fiber_guard_contract tests/fiber_guard_contract.c src/experimental/fiber_posix.c
            src/experimental/fiber_switch_x86_64.S src/experimental/intr_posix.c src/platform/time_posix.c)
        target_include_directories(fiber_guard_contract PRIVATE src/experimental "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(fiber_guard_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(fiber_guard_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_fiber_guard_contract COMMAND fiber_guard_contract)
        set_tests_properties(experimental_fiber_guard_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(signal_context_contract PRIVATE Threads::Threads)
        target_link_libraries(intr_contract PRIVATE Threads::Threads)
        add_test(NAME experimental_intr_contract COMMAND intr_contract)
        set_tests_properties(experimental_intr_contract PROPERTIES TIMEOUT 30)
        add_test(NAME experimental_signal_context_contract COMMAND signal_context_contract)
        set_tests_properties(experimental_signal_context_contract PROPERTIES TIMEOUT 15)
        add_test(NAME experimental_fiber_contract COMMAND fiber_contract)
        set_tests_properties(experimental_fiber_contract PROPERTIES TIMEOUT 45)
        add_test(NAME upstream_thread_identity_contract COMMAND thread_identity_contract)
        set_tests_properties(upstream_thread_identity_contract PROPERTIES TIMEOUT 30)
        add_executable(memory_alloc_contract tests/memory_alloc_contract.c src/platform/memory_alloc_posix.c)
        target_include_directories(memory_alloc_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(memory_alloc_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(memory_alloc_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_memory_alloc_contract COMMAND memory_alloc_contract)
        set_tests_properties(upstream_memory_alloc_contract PROPERTIES TIMEOUT 45)
        add_executable(memory_alloc_failure_contract tests/memory_alloc_failure_contract.c src/platform/memory_alloc_posix.c)
        target_include_directories(memory_alloc_failure_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
        target_compile_options(memory_alloc_failure_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        target_link_libraries(memory_alloc_failure_contract PRIVATE Threads::Threads)
        foreach(symbol malloc free mmap mprotect sysconf)
            target_link_options(memory_alloc_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
        add_test(NAME upstream_memory_alloc_failure_contract COMMAND memory_alloc_failure_contract)
        set_tests_properties(upstream_memory_alloc_failure_contract PROPERTIES TIMEOUT 30)
        if(CMAKE_C_COMPILER_ID MATCHES "Clang")
            # Quoted includes inside the pinned source bypass -isystem. Match
            # its intentional boolean SIMD bitwise operations without editing it.
            set_source_files_properties("${TOTK_PC_SOURCE}/runtime/dispatch.c" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical")
            set_source_files_properties("${TOTK_PC_SOURCE}/runtime/hostfn.c" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical")
            set_source_files_properties("${TOTK_PC_SOURCE}/runtime/fs_host.c" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            find_package(Python3 REQUIRED COMPONENTS Interpreter)
            foreach(target runtime_dispatch_contract runtime_dispatch_reject)
                add_executable(${target} tests/${target}.c tests/runtime_dispatch_support.c
                    src/platform/memory_alloc_posix.c "${TOTK_PC_SOURCE}/runtime/dispatch.c")
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
                target_link_libraries(${target} PRIVATE Threads::Threads)
            endforeach()
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_dispatch_mode_${mode} COMMAND runtime_dispatch_contract ${mode})
                set_tests_properties(upstream_runtime_dispatch_mode_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            add_executable(runtime_dispatch_native_page tests/runtime_dispatch_contract.c
                tests/runtime_dispatch_support.c tests/runtime_native_page_support.c
                src/platform/memory_alloc_posix.c "${TOTK_PC_SOURCE}/runtime/dispatch.c")
            target_include_directories(runtime_dispatch_native_page SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
            target_include_directories(runtime_dispatch_native_page PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_definitions(runtime_dispatch_native_page PRIVATE LAB_NATIVE_PAGE_16K=1)
            target_compile_options(runtime_dispatch_native_page PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            target_link_libraries(runtime_dispatch_native_page PRIVATE Threads::Threads)
            target_link_options(runtime_dispatch_native_page PRIVATE -Wl,--wrap=sysconf -Wl,--wrap=mmap)
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_dispatch_native_page_${mode} COMMAND runtime_dispatch_native_page ${mode})
                set_tests_properties(upstream_runtime_dispatch_native_page_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            add_test(NAME upstream_runtime_dispatch_reject COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_dispatch.py"
                --executable $<TARGET_FILE:runtime_dispatch_reject>
                --output "${CMAKE_CURRENT_BINARY_DIR}/dispatch-fatal-controls")
            set_tests_properties(upstream_runtime_dispatch_reject PROPERTIES TIMEOUT 120)
            foreach(target runtime_hostfn_contract runtime_hostfn_reject)
                add_executable(${target} tests/${target}.c tests/runtime_hostfn_support.c
                    tests/runtime_dispatch_support.c src/platform/memory_alloc_posix.c
                    "${TOTK_PC_SOURCE}/runtime/dispatch.c" "${TOTK_PC_SOURCE}/runtime/hostfn.c")
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
                target_link_libraries(${target} PRIVATE Threads::Threads)
            endforeach()
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_hostfn_mode_${mode} COMMAND runtime_hostfn_contract ${mode})
                set_tests_properties(upstream_runtime_hostfn_mode_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            target_sources(runtime_hostfn_contract PRIVATE tests/runtime_hostfn_linked_fixture.c)
            # Exercise both real runtime units together with strict native-page
            # allocation/protection, not only the standalone dispatcher fixture.
            add_executable(runtime_hostfn_native_page tests/runtime_hostfn_contract.c
                tests/runtime_hostfn_support.c tests/runtime_dispatch_support.c
                tests/runtime_hostfn_linked_fixture.c tests/runtime_native_page_support.c
                src/platform/memory_alloc_posix.c
                "${TOTK_PC_SOURCE}/runtime/dispatch.c" "${TOTK_PC_SOURCE}/runtime/hostfn.c")
            target_include_directories(runtime_hostfn_native_page SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
            target_include_directories(runtime_hostfn_native_page PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(runtime_hostfn_native_page PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            target_link_libraries(runtime_hostfn_native_page PRIVATE Threads::Threads)
            target_link_options(runtime_hostfn_native_page PRIVATE -Wl,--wrap=sysconf -Wl,--wrap=mmap)
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_hostfn_native_page_${mode} COMMAND runtime_hostfn_native_page ${mode})
                set_tests_properties(upstream_runtime_hostfn_native_page_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            add_test(NAME upstream_runtime_hostfn_reject COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_hostfn.py"
                --executable $<TARGET_FILE:runtime_hostfn_reject>
                --output "${CMAKE_CURRENT_BINARY_DIR}/hostfn-fatal-controls")
            set_tests_properties(upstream_runtime_hostfn_reject PROPERTIES TIMEOUT 120)
            # Strictly object-local integration. The ordinary pinned builds and
            # all non-dispatch consumers keep their native platform imports.
            add_library(pinned_dispatch16 OBJECT "${TOTK_PC_SOURCE}/runtime/dispatch.c")
            target_compile_definitions(pinned_dispatch16 PRIVATE
                plat_mem_alloc=lab_rt16_table_alloc plat_mem_protect=lab_rt16_table_protect
                rt_dispatch_reroute=lab_rt16_raw_reroute)
            add_library(pinned_fs_slice OBJECT
                tests/runtime_fs_host_support.c tests/runtime_hostfn_support.c
                src/experimental/native_fs16.c src/experimental/native_image16.c
                src/experimental/native_layout16.c src/experimental/native_dirty16.c
                src/experimental/native_invalidate16.c src/platform/fs_query_posix.c
                src/platform/file_posix.c src/platform/clock_posix.c
                src/platform/time_posix.c src/platform/sync_posix.c
                src/platform/thread_posix.c src/platform/process_posix.c
                src/platform/alloc_posix.c src/platform/thread_identity_posix.c
                "${TOTK_PC_SOURCE}/runtime/fs_host.c" "${TOTK_PC_SOURCE}/runtime/hostfn.c")
            add_executable(runtime_fs_host_contract tests/runtime_fs_host_contract.c
                tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c")
            target_link_options(runtime_fs_host_contract PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
            add_executable(runtime_reroute16_contract tests/runtime_reroute16_contract.c
                tests/runtime_reroute16_io.c src/experimental/fiber_posix.c
                src/experimental/fiber_switch_x86_64.S)
            add_executable(runtime_reroute16_failure_contract tests/runtime_reroute16_failure_contract.c)
            target_link_options(runtime_reroute16_failure_contract PRIVATE -Wl,--wrap=lab_vm16_protect)
            foreach(target runtime_fs_host_contract runtime_reroute16_contract)
                target_link_libraries(${target} PRIVATE pinned_fs_slice)
            endforeach()
            # Hosted cooperative kernel and IPC. Keep synthetic layout and SVC
            # dependencies out of every adapter archive and console target.
            set_source_files_properties("${TOTK_PC_SOURCE}/runtime/kernel.c" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            # Discard the reference's private loader/audio IPC probe entry point.
            set_source_files_properties("${TOTK_PC_SOURCE}/runtime/ipc.c" PROPERTIES
                COMPILE_OPTIONS "-ffunction-sections;-fdata-sections;-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            add_executable(runtime_kernel16_contract tests/runtime_kernel16_contract.c
                tests/runtime_kernel16_support.c tests/runtime_kernel16_ipc.c src/experimental/native_arena16.c
                tests/runtime_kernel16_storage.c tests/runtime_fs_host_support.c
                src/experimental/fiber_posix.c src/experimental/fiber_switch_x86_64.S
                src/experimental/intr_posix.c src/platform/thread_identity_posix.c
                src/platform/thread_posix.c src/platform/time_posix.c
                src/platform/sync_posix.c src/platform/alloc_posix.c
                src/platform/fs_query_posix.c src/platform/file_posix.c
                src/platform/clock_posix.c src/platform/process_posix.c
                "${TOTK_PC_SOURCE}/runtime/kernel.c" "${TOTK_PC_SOURCE}/runtime/hostfn.c"
                "${TOTK_PC_SOURCE}/runtime/ipc.c" "${TOTK_PC_SOURCE}/runtime/fs_host.c")
            target_link_options(runtime_kernel16_contract PRIVATE -Wl,--gc-sections -Wl,--wrap=plat_file_pread)
            target_sources(runtime_kernel16_contract PRIVATE src/platform/identity_posix.c
                src/experimental/native_commit16.c)
            target_link_libraries(runtime_kernel16_contract PRIVATE ${CMAKE_DL_LIBS})
            target_compile_definitions(runtime_kernel16_contract PRIVATE LAB_PINNED_KERNEL=1)
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_kernel16_mode_${mode} COMMAND runtime_kernel16_contract ${mode})
                set_tests_properties(upstream_runtime_kernel16_mode_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            add_test(NAME upstream_runtime_kernel16_restart COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_restart.py"
                --executable $<TARGET_FILE:runtime_kernel16_contract>)
            set_tests_properties(upstream_runtime_kernel16_restart PROPERTIES TIMEOUT 45)
            # Isolated upstream backport: the same contract against a patched kernel.c.
            set(kernel_source "${TOTK_PC_SOURCE}/runtime/kernel.c")
            find_program(LAB_SAVE_PATCH patch REQUIRED)
            set(kernel_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/kernel-inherit-range-check.patch")
            set(kernel_candidate "${CMAKE_CURRENT_BINARY_DIR}/kernel_inherit_candidate.c")
            add_custom_command(OUTPUT "${kernel_candidate}"
                COMMAND "${CMAKE_COMMAND}" -E copy "${kernel_source}" "${kernel_candidate}"
                COMMAND "${LAB_SAVE_PATCH}" --fuzz=0 --no-backup-if-mismatch "${kernel_candidate}" "${kernel_patch}"
                DEPENDS "${kernel_source}" "${kernel_patch}" VERBATIM)
            set_source_files_properties("${kernel_candidate}" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            get_target_property(kernel16_sources runtime_kernel16_contract SOURCES)
            list(REMOVE_ITEM kernel16_sources "${kernel_source}")
            add_executable(runtime_kernel16_inherit_candidate ${kernel16_sources} "${kernel_candidate}")
            target_link_options(runtime_kernel16_inherit_candidate PRIVATE -Wl,--gc-sections -Wl,--wrap=plat_file_pread)
            target_link_libraries(runtime_kernel16_inherit_candidate PRIVATE ${CMAKE_DL_LIBS})
            target_compile_definitions(runtime_kernel16_inherit_candidate PRIVATE LAB_PINNED_KERNEL=1)
            add_test(NAME upstream_runtime_kernel16_inherit_baseline COMMAND runtime_kernel16_contract inherit 1)
            add_test(NAME upstream_runtime_kernel16_inherit_backport COMMAND runtime_kernel16_inherit_candidate inherit 0)
            set_tests_properties(upstream_runtime_kernel16_inherit_baseline
                upstream_runtime_kernel16_inherit_backport PROPERTIES TIMEOUT 45)
            foreach(target runtime_reroute16_contract runtime_reroute16_failure_contract runtime_kernel16_contract
                    runtime_kernel16_inherit_candidate)
                target_sources(${target} PRIVATE src/experimental/native_reroute16.c)
                target_link_libraries(${target} PRIVATE pinned_dispatch16)
            endforeach()
            foreach(target runtime_fs_host_contract runtime_reroute16_contract runtime_reroute16_failure_contract runtime_kernel16_contract
                           runtime_kernel16_inherit_candidate)
                target_sources(${target} PRIVATE tests/runtime_dispatch_support.c
                    src/experimental/native_vm16.c src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c)
                target_link_libraries(${target} PRIVATE Threads::Threads)
            endforeach()
            foreach(target pinned_dispatch16 pinned_fs_slice runtime_fs_host_contract
                           runtime_reroute16_contract runtime_reroute16_failure_contract runtime_kernel16_contract
                           runtime_kernel16_inherit_candidate)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            endforeach()
            foreach(mode 0 1 2)
                add_test(NAME upstream_runtime_reroute16_mode_${mode} COMMAND runtime_reroute16_contract ${mode})
                set_tests_properties(upstream_runtime_reroute16_mode_${mode} PROPERTIES TIMEOUT 60)
            endforeach()
            add_test(NAME upstream_runtime_reroute16_failure_contract COMMAND runtime_reroute16_failure_contract)
            set_tests_properties(upstream_runtime_reroute16_failure_contract PROPERTIES TIMEOUT 60)
            add_test(NAME upstream_runtime_fs_host_contract COMMAND runtime_fs_host_contract)
            set_tests_properties(upstream_runtime_fs_host_contract PROPERTIES TIMEOUT 60)
            add_test(NAME upstream_runtime_fs_host_recovery COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_save_recovery.py"
                --executable $<TARGET_FILE:runtime_fs_host_contract>)
            set_tests_properties(upstream_runtime_fs_host_recovery PROPERTIES TIMEOUT 60)
            # The same pinned save flow over the opt-in PS4 rename candidate.
            get_target_property(fs_slice_sources pinned_fs_slice SOURCES)
            add_library(pinned_fs_slice_serialized OBJECT ${fs_slice_sources})
            target_compile_definitions(pinned_fs_slice_serialized PRIVATE LAB_FS_RENAME_SERIALIZED)
            add_executable(runtime_fs_host_serialized_contract tests/runtime_fs_host_contract.c
                tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c"
                tests/runtime_dispatch_support.c src/experimental/native_vm16.c
                src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c)
            target_link_options(runtime_fs_host_serialized_contract PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
            target_link_libraries(runtime_fs_host_serialized_contract PRIVATE pinned_fs_slice_serialized Threads::Threads)
            foreach(target pinned_fs_slice_serialized runtime_fs_host_serialized_contract)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            endforeach()
            add_test(NAME upstream_runtime_fs_host_serialized_contract COMMAND runtime_fs_host_serialized_contract)
            add_test(NAME upstream_runtime_fs_host_serialized_recovery COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_save_recovery.py"
                --executable $<TARGET_FILE:runtime_fs_host_serialized_contract>)
            add_executable(fs_rename_serialized_contract tests/fs_rename_serialized_contract.c
                src/platform/fs_query_posix.c src/platform/file_posix.c)
            target_compile_definitions(fs_rename_serialized_contract PRIVATE LAB_FS_RENAME_SERIALIZED)
            target_include_directories(fs_rename_serialized_contract PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(fs_rename_serialized_contract PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma)
            target_link_libraries(fs_rename_serialized_contract PRIVATE Threads::Threads)
            add_test(NAME upstream_runtime_fs_host_serialized_rename COMMAND fs_rename_serialized_contract)
            set_tests_properties(upstream_runtime_fs_host_serialized_contract
                upstream_runtime_fs_host_serialized_recovery upstream_runtime_fs_host_serialized_rename
                PROPERTIES TIMEOUT 60)

            # Compare the clean pinned source with one isolated upstream backport.
            set(fs_source "${TOTK_PC_SOURCE}/runtime/fs_host.c")
            set(fs_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/fs-host-superseded-save.patch")
            set(fs_candidate "${CMAKE_CURRENT_BINARY_DIR}/fs_host_recovery_candidate.c")
            find_program(LAB_SAVE_PATCH patch REQUIRED)
            add_custom_command(OUTPUT "${fs_candidate}"
                COMMAND "${LAB_SAVE_PATCH}" --batch --forward --fuzz=0
                    -i "${fs_patch}" -o "${fs_candidate}" "${fs_source}"
                DEPENDS "${fs_source}" "${fs_patch}" VERBATIM)
            list(REMOVE_ITEM fs_slice_sources "${fs_source}")
            set_source_files_properties("${fs_candidate}" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            add_executable(runtime_fs_host_recovery_candidate tests/runtime_fs_host_contract.c
                tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c"
                tests/runtime_dispatch_support.c src/experimental/native_vm16.c
                src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c
                ${fs_slice_sources} "${fs_candidate}")
            target_include_directories(runtime_fs_host_recovery_candidate SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
            target_include_directories(runtime_fs_host_recovery_candidate PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
            target_compile_options(runtime_fs_host_recovery_candidate PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            target_link_options(runtime_fs_host_recovery_candidate PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
            target_link_libraries(runtime_fs_host_recovery_candidate PRIVATE Threads::Threads)
            add_test(NAME upstream_runtime_fs_host_superseded_recovery COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_save_recovery.py"
                --executable $<TARGET_FILE:runtime_fs_host_recovery_candidate>
                --superseded-baseline $<TARGET_FILE:runtime_fs_host_contract>)
            set_tests_properties(upstream_runtime_fs_host_superseded_recovery PROPERTIES TIMEOUT 60)

            # A second isolated backport, again against the clean pinned source.
            set(close_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/fs-host-handle-close.patch")
            set(close_candidate "${CMAKE_CURRENT_BINARY_DIR}/fs_host_close_candidate.c")
            add_custom_command(OUTPUT "${close_candidate}"
                COMMAND "${LAB_SAVE_PATCH}" --batch --forward --fuzz=0
                    -i "${close_patch}" -o "${close_candidate}" "${fs_source}"
                DEPENDS "${fs_source}" "${close_patch}" VERBATIM)
            set_source_files_properties("${close_candidate}" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            add_executable(runtime_fs_host_close_candidate tests/runtime_fs_host_contract.c
                tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c"
                tests/runtime_dispatch_support.c src/experimental/native_vm16.c
                src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c
                ${fs_slice_sources} "${close_candidate}")
            target_include_directories(runtime_fs_host_close_candidate SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
            target_include_directories(runtime_fs_host_close_candidate PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
            target_compile_options(runtime_fs_host_close_candidate PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            target_link_options(runtime_fs_host_close_candidate PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
            target_link_libraries(runtime_fs_host_close_candidate PRIVATE Threads::Threads)
            add_test(NAME upstream_runtime_fs_host_close_race COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_close_race.py"
                --baseline $<TARGET_FILE:runtime_fs_host_contract>
                --candidate $<TARGET_FILE:runtime_fs_host_close_candidate>)
            set_tests_properties(upstream_runtime_fs_host_close_race PROPERTIES TIMEOUT 60)

            # A third isolated backport: renames that moved before returning failure.
            set(unsynced_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/fs-host-ready-published.patch")
            set(unsynced_candidate "${CMAKE_CURRENT_BINARY_DIR}/fs_host_unsynced_candidate.c")
            add_custom_command(OUTPUT "${unsynced_candidate}"
                COMMAND "${LAB_SAVE_PATCH}" --batch --forward --fuzz=0
                    -i "${unsynced_patch}" -o "${unsynced_candidate}" "${fs_source}"
                DEPENDS "${fs_source}" "${unsynced_patch}" VERBATIM)
            set_source_files_properties("${unsynced_candidate}" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            add_executable(runtime_fs_host_unsynced_candidate tests/runtime_fs_host_contract.c
                tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c"
                tests/runtime_dispatch_support.c src/experimental/native_vm16.c
                src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c
                ${fs_slice_sources} "${unsynced_candidate}")
            target_include_directories(runtime_fs_host_unsynced_candidate SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
            target_include_directories(runtime_fs_host_unsynced_candidate PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
            target_compile_options(runtime_fs_host_unsynced_candidate PRIVATE -Wall -Wextra -Werror
                -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
            target_link_options(runtime_fs_host_unsynced_candidate PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
            target_link_libraries(runtime_fs_host_unsynced_candidate PRIVATE Threads::Threads)
            add_test(NAME upstream_runtime_fs_host_unsynced_publish COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_save_recovery.py"
                --executable $<TARGET_FILE:runtime_fs_host_unsynced_candidate>
                --unsynced-baseline $<TARGET_FILE:runtime_fs_host_contract>)
            set_tests_properties(upstream_runtime_fs_host_unsynced_publish PROPERTIES TIMEOUT 60)

            # The three fs_host.c candidates together, with the default rename and
            # with the opt-in PS4 rename candidate.
            set(combined_patch "${CMAKE_CURRENT_SOURCE_DIR}/patches/fs-host-save-combined.patch")
            set(combined_candidate "${CMAKE_CURRENT_BINARY_DIR}/fs_host_combined_candidate.c")
            add_custom_command(OUTPUT "${combined_candidate}"
                COMMAND "${LAB_SAVE_PATCH}" --batch --forward --fuzz=0
                    -i "${combined_patch}" -o "${combined_candidate}" "${fs_source}"
                DEPENDS "${fs_source}" "${combined_patch}" VERBATIM)
            set_source_files_properties("${combined_candidate}" PROPERTIES
                COMPILE_OPTIONS "-Wno-bitwise-instead-of-logical;-Wno-missing-field-initializers")
            add_custom_target(fs_host_combined_source DEPENDS "${combined_candidate}")
            foreach(variant combined combined_serialized)
                set(target runtime_fs_host_${variant}_candidate)
                add_executable(${target} tests/runtime_fs_host_contract.c
                    tests/runtime_fs16_contract.c "${TOTK_PC_SOURCE}/runtime/dispatch.c"
                    tests/runtime_dispatch_support.c src/experimental/native_vm16.c
                    src/experimental/vm_epoch.c src/platform/memory_alloc_posix.c
                    ${fs_slice_sources} "${combined_candidate}")
                add_dependencies(${target} fs_host_combined_source)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
                target_link_options(${target} PRIVATE -Wl,--wrap=plat_fs_rename -Wl,--wrap=plat_fs_unlink
                    -Wl,--wrap=plat_mutex_lock -Wl,--wrap=plat_file_close)
                target_link_libraries(${target} PRIVATE Threads::Threads)
                add_test(NAME upstream_runtime_fs_host_${variant}_recovery COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_save_recovery.py"
                    --executable $<TARGET_FILE:${target}>
                    --combined-baseline $<TARGET_FILE:runtime_fs_host_contract>)
                add_test(NAME upstream_runtime_fs_host_${variant}_close_race COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_close_race.py"
                    --baseline $<TARGET_FILE:runtime_fs_host_contract>
                    --candidate $<TARGET_FILE:${target}>)
                set_tests_properties(upstream_runtime_fs_host_${variant}_recovery
                    upstream_runtime_fs_host_${variant}_close_race PROPERTIES TIMEOUT 90)
            endforeach()
            target_compile_definitions(runtime_fs_host_combined_serialized_candidate PRIVATE LAB_FS_RENAME_SERIALIZED)

            # The hosted kernel with every adopted candidate in it: patched kernel.c
            # and the combined fs_host.c, with the default and the PS4 rename.
            add_custom_target(kernel_inherit_source DEPENDS "${kernel_candidate}")
            add_dependencies(runtime_kernel16_inherit_candidate kernel_inherit_source)
            get_target_property(integrated_sources runtime_kernel16_inherit_candidate SOURCES)
            list(REMOVE_ITEM integrated_sources "${TOTK_PC_SOURCE}/runtime/fs_host.c")
            foreach(variant integrated integrated_serialized)
                set(target runtime_kernel16_${variant}_candidate)
                add_executable(${target} ${integrated_sources} "${combined_candidate}")
                add_dependencies(${target} fs_host_combined_source kernel_inherit_source)
                target_include_directories(${target} SYSTEM PRIVATE "${TOTK_PC_SOURCE}/runtime")
                target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform" src/experimental)
                target_compile_options(${target} PRIVATE -Wall -Wextra -Werror
                    -march=btver2 -mno-avx2 -mno-fma -fno-strict-aliasing)
                target_sources(${target} PRIVATE tests/runtime_kernel16_loader.c
                    tests/runtime_kernel16_session.c src/experimental/media_session.c
                    src/experimental/audio_grain.c
                    src/experimental/media_pcm.c src/experimental/pad_report.c
                    src/experimental/module_manifest.c src/experimental/module_symbols.c
                    src/experimental/romfs_index.c src/experimental/resource_cache.c
                    src/experimental/native_image16.c src/experimental/native_layout16.c)
                target_compile_definitions(${target} PRIVATE LAB_PINNED_KERNEL=1 LAB_SYNTHETIC_LOADER)
                set(session_options "")
                if(variant STREQUAL "integrated_serialized")
                    set(session_options --ps4-storage)
                endif()
                add_test(NAME upstream_runtime_kernel16_${variant}_session COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_session.py"
                    --executable $<TARGET_FILE:${target}> ${session_options})
                set_tests_properties(upstream_runtime_kernel16_${variant}_session PROPERTIES TIMEOUT 120)
                set(loader_options "")
                if(TOTK_LAB_HOST_ZSTD)
                    target_sources(${target} PRIVATE src/experimental/native_zstd16.c)
                    target_include_directories(${target} PRIVATE src "${LAB_ZSTD_INCLUDE_DIR}")
                    target_link_libraries(${target} PRIVATE "${LAB_ZSTD_LIBRARY}")
                    target_compile_definitions(${target} PRIVATE LAB_KERNEL_ZSTD)
                    set(loader_options --zstd)
                endif()
                add_test(NAME upstream_runtime_kernel16_${variant}_loader COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_loader.py"
                    --executable $<TARGET_FILE:${target}> ${loader_options})
                set_tests_properties(upstream_runtime_kernel16_${variant}_loader PROPERTIES TIMEOUT 90)
                target_link_options(${target} PRIVATE -Wl,--gc-sections -Wl,--wrap=plat_file_pread)
                target_link_libraries(${target} PRIVATE pinned_dispatch16 Threads::Threads ${CMAKE_DL_LIBS})
                foreach(mode 0 1 2)
                    add_test(NAME upstream_runtime_kernel16_${variant}_mode_${mode} COMMAND ${target} ${mode})
                    set_tests_properties(upstream_runtime_kernel16_${variant}_mode_${mode} PROPERTIES TIMEOUT 60)
                endforeach()
                add_test(NAME upstream_runtime_kernel16_${variant}_restart COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_restart.py"
                    --executable $<TARGET_FILE:${target}>)
                add_test(NAME upstream_runtime_kernel16_${variant}_inherit COMMAND ${target} inherit 0)
                set_tests_properties(upstream_runtime_kernel16_${variant}_restart
                    upstream_runtime_kernel16_${variant}_inherit PROPERTIES TIMEOUT 45)
            endforeach()
            target_compile_definitions(runtime_kernel16_integrated_serialized_candidate PRIVATE
                LAB_FS_RENAME_SERIALIZED LAB_FILE_SIZE_SEEK LAB_KERNEL_PS4_STORAGE)
            target_link_options(runtime_kernel16_integrated_serialized_candidate PRIVATE
                -Wl,--wrap=fstat -Wl,--wrap=fstatat -Wl,--wrap=link -Wl,--wrap=plat_fs_rename)
            add_test(NAME upstream_runtime_kernel16_ps4_storage_restart COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_restart.py" --ps4-storage
                --executable $<TARGET_FILE:runtime_kernel16_integrated_serialized_candidate>)
            set_tests_properties(upstream_runtime_kernel16_ps4_storage_restart PROPERTIES TIMEOUT 60)
            foreach(stage before after)
                set(test upstream_runtime_kernel16_ps4_storage_${stage}_ready)
                add_test(NAME ${test} COMMAND "${Python3_EXECUTABLE}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_runtime_kernel16_restart.py" --ps4-storage
                    --interrupt ${stage}-ready
                    --executable $<TARGET_FILE:runtime_kernel16_integrated_serialized_candidate>)
                set_tests_properties(${test} PROPERTIES TIMEOUT 60)
            endforeach()
        endif()
        foreach(target fs_query_contract fs_query_failure_contract fs_directory_contract)
            add_executable(${target} tests/${target}.c src/platform/fs_query_posix.c)
            target_include_directories(${target} PRIVATE "${TOTK_PC_SOURCE}/runtime/platform")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
            target_link_libraries(${target} PRIVATE Threads::Threads)
        endforeach()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/query-fixture")
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/query-fixture/synthetic.txt" "original laboratory fixture\n")
        add_test(NAME upstream_fs_query_contract COMMAND fs_query_contract)
        add_test(NAME upstream_fs_directory_contract COMMAND fs_directory_contract)
        add_test(NAME upstream_fs_query_failure_contract COMMAND fs_query_failure_contract "${CMAKE_CURRENT_BINARY_DIR}/query-fixture")
        set_tests_properties(upstream_fs_query_contract upstream_fs_query_failure_contract upstream_fs_directory_contract PROPERTIES TIMEOUT 60)
        foreach(symbol open close fdopendir closedir readdir fstatat lstat statvfs)
            target_link_options(fs_query_failure_contract PRIVATE -Wl,--wrap=${symbol})
        endforeach()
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
        add_executable(frame_policy_contract tests/frame_policy_contract.c src/experimental/frame_policy.c)
        target_include_directories(frame_policy_contract PRIVATE src/experimental)
        target_compile_options(frame_policy_contract PRIVATE -Wall -Wextra -Werror -march=btver2 -mno-avx2 -mno-fma)
        add_test(NAME upstream_frame_policy_contract COMMAND frame_policy_contract)
        set_tests_properties(upstream_frame_policy_contract PROPERTIES TIMEOUT 15)
        target_link_libraries(thread_contract PRIVATE Threads::Threads)
        add_test(NAME upstream_thread_contract COMMAND thread_contract)
        set_tests_properties(upstream_thread_contract PROPERTIES TIMEOUT 30)
        target_link_libraries(platform_contract PRIVATE m)
        add_test(NAME upstream_platform_contract COMMAND platform_contract)
        set_tests_properties(upstream_platform_contract PROPERTIES TIMEOUT 15)
    endif()
endif()
