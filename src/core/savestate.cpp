// Copyright 2020-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstring>
#include <istream>
#include <set>
#include <sstream>
#include <string_view>
#include <cryptopp/hex.h>
#include <fmt/ranges.h>
#include "common/archives.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/scm_rev.h"
#include "common/swap.h"
#include "common/zstd_compression.h"
#include "core/core.h"
#include "core/loader/loader.h"
#include "core/movie.h"
#include "core/savestate.h"
#include "network/network.h"

namespace Core {

#pragma pack(push, 1)
struct CSTHeader {
    std::array<u8, 4> filetype{};    /// Unique Identifier to check the file type (always "CST"0x1B)
    u64_le program_id{};             /// ID of the ROM being executed. Also called title_id
    std::array<u8, 20> revision{};   /// Git hash of the revision this savestate was created with
    u64_le time{};                   /// The time when this save state was created
    std::array<u8, 20> build_name{}; /// The build name (Canary/Nightly) with the version number
    u32_le zero{};                   /// Should be zero, just in case.
    std::array<u8, 20> build_version{}; /// Latest build version, used as compatibility.
    u32_le zero_2{};                    /// Should be zero, just in case.

    std::array<u8, 168> reserved{}; /// Make heading 256 bytes so it has consistent size
};
static_assert(sizeof(CSTHeader) == 256, "CSTHeader should be 256 bytes");
#pragma pack(pop)

constexpr std::array<u8, 4> header_magic_bytes{{'C', 'S', 'T', 0x1B}};

// Only changes when the project moves on to another official version, as savestates of one version
// do not work in another. All builds that are based on the same one can load each other's.
static std::string GetCompatibleVersion() {
#ifdef FORK_OFFICIAL_VERSION
    if (constexpr std::string_view version = FORK_OFFICIAL_VERSION; !version.empty()) {
        return std::string{version};
    }
#endif
    return Common::g_build_version;
}

// The first builds of this fork did not store which version they are based on, and named themselves
// after their commit. All of them have the format of this official version.
static bool IsFromEarlyForkBuild(const std::string& build_name, const std::string& build_version) {
    constexpr std::string_view EarlyVersion = "2128.0-alpha1";
    constexpr std::size_t CommitLength = 7;
    return GetCompatibleVersion() == EarlyVersion && build_version.empty() &&
           build_name.size() == CommitLength &&
           build_name.find_first_not_of("0123456789abcdef") == std::string::npos;
}

static std::string GetSaveStatePathWithoutExtension(u64 program_id, u64 movie_id, u32 slot) {
    if (movie_id) {
        return fmt::format("{}{:016X}.movie{:016X}.{:02d}",
                           FileUtil::GetUserPath(FileUtil::UserPath::StatesDir), program_id,
                           movie_id, slot);
    } else {
        return fmt::format("{}{:016X}.{:02d}", FileUtil::GetUserPath(FileUtil::UserPath::StatesDir),
                           program_id, slot);
    }
}

static std::string GetSaveStatePath(u64 program_id, u64 movie_id, u32 slot) {
    return GetSaveStatePathWithoutExtension(program_id, movie_id, slot) + ".cst";
}

std::string GetSaveStatePicturePath(u64 program_id, u64 movie_id, u32 slot) {
    return GetSaveStatePathWithoutExtension(program_id, movie_id, slot) + ".png";
}

static bool ValidateSaveState(const CSTHeader& header, SaveStateInfo& info, u64 program_id,
                              u64 movie_id) {
    const auto path = GetSaveStatePath(program_id, movie_id, info.slot);
    if (header.filetype != header_magic_bytes) {
        LOG_WARNING(Core, "Invalid save state file {}", path);
        return false;
    }
    info.time = header.time;

    if (header.program_id != program_id) {
        LOG_WARNING(Core, "Save state file isn't for the current game {}", path);
        return false;
    }
    const std::string revision = fmt::format("{:02x}", fmt::join(header.revision, ""));
    const std::string build_name =
        header.zero == 0 ? reinterpret_cast<const char*>(header.build_name.data()) : "";
    const std::string build_version =
        header.zero_2 == 0 ? reinterpret_cast<const char*>(header.build_version.data()) : "";

    if (revision == Common::g_scm_rev) {
        info.status = SaveStateInfo::ValidationStatus::OK;
    } else {
        info.build_name = build_name;
        info.build_version = build_version;

        info.status = GetCompatibleVersion() == info.build_version ||
                              IsFromEarlyForkBuild(info.build_name, info.build_version)
                          ? SaveStateInfo::ValidationStatus::RevisionMismatch
                          : SaveStateInfo::ValidationStatus::BuildMismatch;
    }
    return true;
}

/// Calls the function with the name and size of all files that belong to savestates of the program.
static void ForEachSaveStateFile(u64 program_id, const auto& function) {
    const std::string& directory = FileUtil::GetUserPath(FileUtil::UserPath::StatesDir);
    const std::string prefix = fmt::format("{:016X}.", program_id);
    FileUtil::FSTEntry entries;
    FileUtil::ScanDirectoryTree(directory, entries);
    for (const auto& entry : entries.children) {
        const std::string& name = entry.virtualName;
        if (!entry.isDirectory && name.starts_with(prefix) &&
            (name.ends_with(".cst") || name.ends_with(".png"))) {
            function(name, entry.size);
        }
    }
}

std::vector<SaveStateInfo> ListSaveStates(u64 program_id, u64 movie_id, u32 max_slot) {
    // There can be many slots, so only the files that exist are looked at
    const std::string first_path = GetSaveStatePathWithoutExtension(program_id, movie_id, 0);
    const std::string prefix{
        FileUtil::GetFilename(first_path.substr(0, first_path.rfind('.') + 1))};
    std::set<u32> slots;
    ForEachSaveStateFile(program_id, [&](std::string_view name, u64) {
        if (!name.starts_with(prefix) || !name.ends_with(".cst")) {
            return;
        }
        const std::string_view number =
            name.substr(prefix.size(), name.size() - prefix.size() - std::strlen(".cst"));
        u32 slot{};
        const auto [end, error] =
            std::from_chars(number.data(), number.data() + number.size(), slot);
        if (error == std::errc{} && end == number.data() + number.size() && slot <= max_slot &&
            number == fmt::format("{:02d}", slot)) {
            slots.insert(slot);
        }
    });

    std::vector<SaveStateInfo> result;
    result.reserve(slots.size());
    for (const u32 slot : slots) {
        SaveStateInfo info = GetSaveStateInfo(program_id, movie_id, slot);
        if (info.slot == slot) {
            result.emplace_back(std::move(info));
        }
    }
    return result;
}

u32 GetLatestSaveStateSlot(const std::vector<SaveStateInfo>& savestates) {
    u32 latest = 1;
    u64 latest_time = 0;
    for (const auto& savestate : savestates) {
        // The higher slot wins if two have the same time
        if (savestate.slot != 0 && savestate.time >= latest_time) {
            latest = savestate.slot;
            latest_time = savestate.time;
        }
    }
    return latest;
}

u32 GetNextSaveStateSlot(u32 slot) {
    return slot >= MaxSaveStateSlot ? 1 : slot + 1;
}

u32 GetPreviousSaveStateSlot(u32 slot, const std::vector<SaveStateInfo>& savestates) {
    if (slot > 1) {
        return slot - 1;
    }
    const bool is_used = !savestates.empty() && savestates.back().slot > 1;
    return is_used ? savestates.back().slot : MaxSaveStateSlot;
}

SaveStateUsage GetSaveStateUsage(u64 program_id) {
    SaveStateUsage usage;
    ForEachSaveStateFile(program_id, [&](std::string_view name, u64 size) {
        usage.size += size;
        usage.count += name.ends_with(".cst") ? 1 : 0;
    });
    return usage;
}

bool DeleteSaveStates(u64 program_id) {
    bool is_successful = true;
    ForEachSaveStateFile(program_id, [&](const std::string& name, u64) {
        is_successful &=
            FileUtil::Delete(FileUtil::GetUserPath(FileUtil::UserPath::StatesDir) + name);
    });
    return is_successful;
}

SaveStateInfo GetSaveStateInfo(u64 program_id, u64 movie_id, u32 slot) {
    SaveStateInfo info{};
    info.slot = std::numeric_limits<u32>::max();

    const auto path = GetSaveStatePath(program_id, movie_id, slot);
    if (!FileUtil::Exists(path)) {
        return info;
    }

    FileUtil::IOFile file(path, "rb");
    if (!file) {
        LOG_ERROR(Core, "Could not open file {}", path);
        return info;
    }
    CSTHeader header;
    if (file.GetSize() < sizeof(header)) {
        LOG_ERROR(Core, "File too small {}", path);
        return info;
    }
    if (file.ReadBytes(&header, sizeof(header)) != sizeof(header)) {
        LOG_ERROR(Core, "Could not read from file {}", path);
        return info;
    }
    if (ValidateSaveState(header, info, program_id, movie_id)) {
        info.slot = slot;
    }
    return info;
}

static CSTHeader MakeHeader(u64 title_id) {
    CSTHeader header{};
    header.filetype = header_magic_bytes;
    header.program_id = title_id;
    std::string rev_bytes;
    CryptoPP::StringSource ss(Common::g_scm_rev, true,
                              new CryptoPP::HexDecoder(new CryptoPP::StringSink(rev_bytes)));
    std::memcpy(header.revision.data(), rev_bytes.data(),
                std::min(rev_bytes.size(), sizeof(header.revision)));
    header.time = std::chrono::duration_cast<std::chrono::seconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count();
    const auto copy_text = [](std::array<u8, 20>& target, const std::string& text) {
        std::memcpy(target.data(), text.data(), std::min(text.size(), target.size() - 1));
    };
    copy_text(header.build_name, Common::g_build_fullname);
    copy_text(header.build_version, GetCompatibleVersion());
    return header;
}

void System::SaveState(u32 slot) const {
    if (app_loader) {
        if (!app_loader->SupportsSaveStates()) {
            throw std::runtime_error("Savestates are not supported by the current application "
                                     "loader (Artic Base).");
        }
    }

    std::ostringstream sstream{std::ios_base::binary};
    // Serialize
    oarchive oa{sstream};
    oa&* this;

    const std::string str{std::move(sstream).str()};
    const auto data = std::span<const u8>{reinterpret_cast<const u8*>(str.data()), str.size()};
    auto buffer = Common::Compression::CompressDataZSTDDefault(data);

    const u64 movie_id = movie.GetCurrentMovieID();
    const auto path = GetSaveStatePath(title_id, movie_id, slot);
    if (!FileUtil::CreateFullPath(path)) {
        throw std::runtime_error("Could not create path " + path);
    }

    FileUtil::IOFile file(path, "wb");
    if (!file) {
        throw std::runtime_error("Could not open file " + path);
    }

    const CSTHeader header = MakeHeader(title_id);
    if (file.WriteBytes(&header, sizeof(header)) != sizeof(header) ||
        file.WriteBytes(buffer.data(), buffer.size()) != buffer.size()) {
        throw std::runtime_error("Could not write to file " + path);
    }
}

void System::LoadState(u32 slot) {
    if (app_loader) {
        if (!app_loader->SupportsSaveStates()) {
            throw std::runtime_error("Savestates are not supported by the current application "
                                     "loader (Artic Base)");
        }
    }
    auto room_member = Network::GetRoomMember().lock();
    if (room_member && room_member->IsConnected()) {
        throw std::runtime_error("Unable to load while connected to multiplayer");
    }

    const u64 movie_id = movie.GetCurrentMovieID();
    const auto path = GetSaveStatePath(title_id, movie_id, slot);

    std::vector<u8> compressed;
    {
        std::vector<u8> buffer(FileUtil::GetSize(path) - sizeof(CSTHeader));

        FileUtil::IOFile file(path, "rb");

        // load header
        CSTHeader header;
        if (file.ReadBytes(&header, sizeof(header)) != sizeof(header)) {
            throw std::runtime_error("Could not read from file at " + path);
        }

        // validate header
        SaveStateInfo info;
        info.slot = slot;
        if (!ValidateSaveState(header, info, title_id, movie_id) ||
            info.status == SaveStateInfo::ValidationStatus::BuildMismatch) {
            throw std::runtime_error("Invalid savestate");
        }

        if (file.ReadBytes(buffer.data(), buffer.size()) != buffer.size()) {
            throw std::runtime_error("Could not read from file at " + path);
        }
        compressed = std::move(buffer);
    }
    LoadStateData(compressed);
}

void System::LoadStateData(std::span<const u8> compressed) {
    // Stream-decompress directly into the archive to avoid holding the full state in RAM.
    Common::Compression::ZstdInputStreambuf buffer{compressed};
    std::istream stream{&buffer};
    iarchive ia{stream};
    ia&* this;
}

std::vector<u8> System::SaveStateBuffer() const {
    std::ostringstream sstream{std::ios_base::binary};
    // Serialize
    oarchive oa{sstream};
    oa&* this;

    const std::string str{std::move(sstream).str()};
    const auto data = std::span<const u8>{reinterpret_cast<const u8*>(str.data()), str.size()};
    auto buffer = Common::Compression::CompressDataZSTDDefault(data);

    const CSTHeader header = MakeHeader(title_id);
    std::vector<u8> result((u8*)&header, (u8*)&header + sizeof(header));
    std::copy(buffer.begin(), buffer.end(), std::back_inserter(result));

    return result;
}

bool System::LoadStateBuffer(std::span<const u8> buffer) {
    CSTHeader header;

    if (buffer.size() < sizeof(header)) {
        LOG_ERROR(Core, "Save state too small");
        return false;
    }

    std::memcpy(&header, buffer.data(), sizeof(header));

    if (header.filetype != header_magic_bytes) {
        LOG_ERROR(Core, "Invalid save state");
        return false;
    }

    if (header.program_id != title_id) {
        LOG_ERROR(Core, "Save state isn't for the current game");
        return false;
    }
    std::string revision = fmt::format("{:02x}", fmt::join(header.revision, ""));
    if (revision != Common::g_scm_rev) {
        LOG_ERROR(Core,
                  "Save state file created from a different revision (core: {}, savestate: {})",
                  Common::g_scm_rev, revision);
        return false;
    }

    LoadStateData(buffer.subspan(sizeof(CSTHeader)));
    return true;
}

} // namespace Core
