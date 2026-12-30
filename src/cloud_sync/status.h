// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

namespace CloudSync {

/// Outcome of every operation that can fail. Nothing here is ever ignored silently.
enum class Status {
    Success,
    /// The save holds no progress: never recorded as a version, so it can never replace one.
    EmptySave,
    /// The save matches the version it was compared to.
    Unchanged,
    /// The save was modified while it was being read. Retry later.
    ChangedDuringCopy,
    /// A name cannot be stored safely on every platform, or tries to leave the save directory.
    UnsafePath,
    /// Reading or writing failed (full disk, permissions, file in use).
    IoError,
    /// The save is a link to another disk: it cannot be replaced at once.
    OtherDisk,
    /// Stored data does not match its hash, or is malformed.
    Corrupted,
    NotFound,
    /// Stopped halfway. Restorer::Recover will finish or cancel the operation.
    Interrupted,
};

} // namespace CloudSync
