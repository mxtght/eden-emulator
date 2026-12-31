# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# SPDX-FileCopyrightText: 2018 yuzu Emulator Project
# SPDX-License-Identifier: GPL-2.0-or-later

add_executable(tests
    cloud_sync/cloud_cleaner.cpp
    cloud_sync/cloud_folder.cpp
    cloud_sync/cloud_transfer.cpp
    cloud_sync/directory_util.cpp
    cloud_sync/fake_cloud.h
    cloud_sync/fake_services.h
    cloud_sync/history.cpp
    cloud_sync/platform.cpp
    cloud_sync/real_service.cpp
    cloud_sync/restorer.cpp
    cloud_sync/retention.cpp
    cloud_sync/service.cpp
    cloud_sync/services.cpp
    cloud_sync/sync_manager.cpp
    cloud_sync/sync_manager_limits.cpp
    cloud_sync/temporary_save.h
    cloud_sync/version.cpp
    cloud_sync/version_store.cpp
    common/bit_field.cpp
    common/cityhash.cpp
    common/container_hash.cpp
    common/fibers.cpp
    common/host_memory.cpp
    common/param_package.cpp
    common/range_map.cpp
    common/ring_buffer.cpp
    common/scratch_buffer.cpp
    common/undefined_fix.cpp
    common/unique_function.cpp
    core/cloud_save.cpp
    core/amiibo_crypto.cpp
    core/core_timing.cpp
    core/file_sys/nca_metadata.cpp
    core/file_sys/program_metadata.cpp
    core/loader/extracted_nsp.cpp
    core/internal_network/network.cpp
    video_core/memory_tracker.cpp
    video_core/sw_blitter.cpp
    input_common/calibration_configuration_job.cpp
)

create_target_directory_groups(tests)

if (MINGW)
    # std::exchange needs it with libstdc++
    set_source_files_properties(common/unique_function.cpp PROPERTIES COMPILE_OPTIONS "-include;utility")
endif()

target_link_libraries(tests PRIVATE cloud_sync common core input_common video_core)
target_link_libraries(tests PRIVATE ${PLATFORM_LIBRARIES} Catch2::Catch2WithMain
    Threads::Threads OpenSSL::SSL OpenSSL::Crypto)

add_test(NAME tests COMMAND tests)

# needed for vma
if (NOT MSVC)
    target_compile_options(tests PRIVATE
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-conversion>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-unused-variable>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-unused-parameter>
        $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-missing-field-initializers>)
endif()
