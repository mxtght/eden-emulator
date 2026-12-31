# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(cloud_sync STATIC
    backblaze.cpp
    backblaze.h
    cloud_browser.h
    cloud_cleaner.cpp
    cloud_cleaner.h
    cloud_folder.cpp
    cloud_folder.h
    cloud_provider.h
    cloud_transfer.cpp
    cloud_transfer.h
    crypto.cpp
    crypto.h
    directory_util.cpp
    directory_util.h
    file_util.cpp
    file_util.h
    history.cpp
    history.h
    http.cpp
    http.h
    http_windows.cpp
    json.cpp
    json.h
    limits.cpp
    limits.h
    onedrive.cpp
    onedrive.h
    platform.cpp
    platform.h
    restorer.cpp
    restorer.h
    retention.cpp
    retention.h
    safety_clock.cpp
    safety_clock.h
    service.cpp
    service.h
    shared_limits.cpp
    shared_limits.h
    snapshot.cpp
    snapshot.h
    status.h
    sync_manager.cpp
    sync_manager.h
    version.cpp
    version.h
    version_store.cpp
    version_store.h
    version_store_pruning.cpp
)

create_target_directory_groups(cloud_sync)
target_link_libraries(cloud_sync PRIVATE OpenSSL::Crypto jacinth::jacinth PUBLIC Threads::Threads)
if (WIN32)
    target_link_libraries(cloud_sync PRIVATE crypt32 winhttp ws2_32)
endif()
