# SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(cloud_sync STATIC
    cloud_provider.h
    cloud_transfer.cpp
    cloud_transfer.h
    file_util.cpp
    file_util.h
    restorer.cpp
    restorer.h
    snapshot.cpp
    snapshot.h
    status.h
    sync_manager.cpp
    sync_manager.h
    version.cpp
    version.h
    version_store.cpp
    version_store.h
)

create_target_directory_groups(cloud_sync)
target_link_libraries(cloud_sync PRIVATE OpenSSL::Crypto PUBLIC Threads::Threads)
