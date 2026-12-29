// Copyright 2020-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <cstddef>
#include <string>
#include <vector>
#include "common/common_types.h"

namespace Core {

struct SaveStateInfo {
    u32 slot;
    u64 time;
    enum class ValidationStatus {
        OK,
        RevisionMismatch,
        BuildMismatch,
    } status;
    std::string build_name;
    std::string build_version;
};

/// Count of savestate slots that have a menu item of their own. The first one is the quicksave.
constexpr u32 SaveStateSlotCount = 11;

/// The slots that can be selected go from 1 to this one.
constexpr u32 MaxSaveStateSlot = 999;

/// Returns the savestates in the slots up to max_slot, sorted by slot.
std::vector<SaveStateInfo> ListSaveStates(u64 program_id, u64 movie_id,
                                          u32 max_slot = SaveStateSlotCount - 1);

SaveStateInfo GetSaveStateInfo(u64 program_id, u64 movie_id, u32 slot);

/// Returns the slot with the most recent savestate, or the first slot if there is none. The
/// quicksave does not count.
u32 GetLatestSaveStateSlot(const std::vector<SaveStateInfo>& savestates);

/// Goes through all slots and then starts over.
u32 GetNextSaveStateSlot(u32 slot);

/// Goes from the first slot to the last one that is used, or to the last of all if none is.
u32 GetPreviousSaveStateSlot(u32 slot, const std::vector<SaveStateInfo>& savestates);

/// Returns where the picture of a savestate is stored.
std::string GetSaveStatePicturePath(u64 program_id, u64 movie_id, u32 slot);

struct SaveStateUsage {
    std::size_t count = 0; ///< Number of savestates
    u64 size = 0;          ///< Size of the savestates and their pictures in bytes
};

/// Finds out how much space all savestates of a program take, including the ones of movies.
SaveStateUsage GetSaveStateUsage(u64 program_id);

/// Deletes all savestates of a program and their pictures. Returns false if some of the files could
/// not be deleted.
bool DeleteSaveStates(u64 program_id);

} // namespace Core
