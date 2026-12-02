// Resource packs: plain zip archives (or a plain directory in dev mode) that
// are mounted process-wide and searched in priority order. The builtin pack
// (fluent2 theme + curated icons) is always present at the lowest priority.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dg::res {

// Limits for untrusted archives.
inline constexpr std::uint64_t kMaxArchiveBytes = 1ULL << 30;   // archive file / memory image
inline constexpr std::uint32_t kMaxEntries = 50000;
inline constexpr std::uint64_t kMaxEntryBytes = 64ULL << 20;    // one uncompressed file
inline constexpr std::uint64_t kMaxTotalBytes = 512ULL << 20;   // sum of uncompressed sizes

// A normalised, safe pack-relative path: no leading '/', no drive letter, no
// backslash, no empty/'.'/'..' segment, no NUL. Returns false when unsafe.
bool safe_path(const std::string& path);

// Each returns a mount id > 0, or 0 with `error` set. Higher priority is
// searched first; equal priorities: the most recently mounted first.
int mount_file(const std::string& path, int priority, std::string& error);
int mount_memory(const void* bytes, std::size_t len, int priority, std::string& error);
int mount_dir(const std::string& dir, int priority, std::string& error);
bool unmount(int id);

// Reads `path` from the first mount that has it (builtin pack last).
std::optional<std::vector<std::uint8_t>> read(const std::string& path, std::string& error);
bool exists(const std::string& path);

}  // namespace dg::res
