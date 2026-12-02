#include "res/respack.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>

#include "miniz.h"

extern "C" {
extern const unsigned char dg_builtin_pack_data[];
extern const unsigned long dg_builtin_pack_size;
}

namespace dg::res {
namespace {

struct Mount {
  int id = 0;
  int priority = 0;
  bool builtin = false;
  std::vector<std::uint8_t> memory;  // memory mounts; builtin points at static data instead
  std::string dir;                   // directory mounts
  std::unique_ptr<mz_zip_archive> zip;  // zip mounts (file or memory)
  std::mutex zip_mutex;
};

struct Registry {
  std::mutex mutex;
  std::vector<std::shared_ptr<Mount>> mounts;
  int next_id = 1;
};

Registry& registry() {
  static Registry r;
  return r;
}

std::shared_ptr<Mount> make_builtin() {
  auto m = std::make_shared<Mount>();
  m->id = 0;
  m->priority = INT32_MIN;
  m->builtin = true;
  m->zip = std::make_unique<mz_zip_archive>();
  std::memset(m->zip.get(), 0, sizeof(mz_zip_archive));
  if (!mz_zip_reader_init_mem(m->zip.get(), dg_builtin_pack_data, dg_builtin_pack_size, 0)) {
    return nullptr;
  }
  return m;
}

// Validates every entry of an opened archive.
bool validate_zip(mz_zip_archive& zip, std::string& error) {
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  if (count > kMaxEntries) {
    error = "archive has too many entries";
    return false;
  }
  std::uint64_t total = 0;
  for (mz_uint i = 0; i < count; ++i) {
    mz_zip_archive_file_stat st;
    if (!mz_zip_reader_file_stat(&zip, i, &st)) {
      error = "corrupt zip directory";
      return false;
    }
    if (st.m_is_encrypted || !st.m_is_supported) {
      error = std::string("unsupported (encrypted/unknown method) entry: ") + st.m_filename;
      return false;
    }
    std::string name = st.m_filename;
    if (st.m_is_directory) {
      if (!name.empty() && name.back() == '/') {
        name.pop_back();
      }
      if (!name.empty() && !safe_path(name)) {
        error = "unsafe path in archive: " + std::string(st.m_filename);
        return false;
      }
      continue;
    }
    if (!safe_path(name)) {
      error = "unsafe path in archive: " + name;
      return false;
    }
    if (st.m_uncomp_size > kMaxEntryBytes) {
      error = "entry too large: " + name;
      return false;
    }
    total += st.m_uncomp_size;
    if (total > kMaxTotalBytes) {
      error = "archive uncompressed size exceeds the limit";
      return false;
    }
  }
  return true;
}

int add_mount(std::shared_ptr<Mount> m, int priority) {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  m->id = r.next_id++;
  m->priority = priority;
  r.mounts.push_back(std::move(m));
  return r.mounts.back()->id;
}

std::vector<std::shared_ptr<Mount>> snapshot() {
  Registry& r = registry();
  std::vector<std::shared_ptr<Mount>> list;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    list = r.mounts;
  }
  static std::shared_ptr<Mount> builtin = make_builtin();
  if (builtin) {
    list.push_back(builtin);
  }
  // Highest priority first; later mounts (higher id) first on ties.
  std::stable_sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
    if (a->priority != b->priority) {
      return a->priority > b->priority;
    }
    return a->id > b->id;
  });
  return list;
}

}  // namespace

bool safe_path(const std::string& path) {
  if (path.empty() || path.front() == '/' || path.find('\\') != std::string::npos ||
      path.find('\0') != std::string::npos) {
    return false;
  }
  if (path.size() >= 2 && path[1] == ':') {
    return false;
  }
  std::size_t start = 0;
  while (start <= path.size()) {
    std::size_t end = path.find('/', start);
    if (end == std::string::npos) {
      end = path.size();
    }
    const std::string seg = path.substr(start, end - start);
    if (seg.empty() || seg == "." || seg == "..") {
      return false;
    }
    start = end + 1;
  }
  return true;
}

int mount_file(const std::string& path, int priority, std::string& error) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) {
    error = "cannot open pack file: " + path;
    return 0;
  }
  if (size > kMaxArchiveBytes) {
    error = "pack file too large";
    return 0;
  }
  auto m = std::make_shared<Mount>();
  m->zip = std::make_unique<mz_zip_archive>();
  std::memset(m->zip.get(), 0, sizeof(mz_zip_archive));
  if (!mz_zip_reader_init_file(m->zip.get(), path.c_str(), 0)) {
    error = "not a valid zip: " + path;
    return 0;
  }
  if (!validate_zip(*m->zip, error)) {
    mz_zip_reader_end(m->zip.get());
    return 0;
  }
  return add_mount(std::move(m), priority);
}

int mount_memory(const void* bytes, std::size_t len, int priority, std::string& error) {
  if (bytes == nullptr || len == 0 || len > kMaxArchiveBytes) {
    error = "invalid pack memory";
    return 0;
  }
  auto m = std::make_shared<Mount>();
  m->memory.assign(static_cast<const std::uint8_t*>(bytes),
                   static_cast<const std::uint8_t*>(bytes) + len);
  m->zip = std::make_unique<mz_zip_archive>();
  std::memset(m->zip.get(), 0, sizeof(mz_zip_archive));
  if (!mz_zip_reader_init_mem(m->zip.get(), m->memory.data(), m->memory.size(), 0)) {
    error = "memory is not a valid zip";
    return 0;
  }
  if (!validate_zip(*m->zip, error)) {
    mz_zip_reader_end(m->zip.get());
    return 0;
  }
  return add_mount(std::move(m), priority);
}

int mount_dir(const std::string& dir, int priority, std::string& error) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    error = "not a directory: " + dir;
    return 0;
  }
  auto m = std::make_shared<Mount>();
  m->dir = dir;
  return add_mount(std::move(m), priority);
}

bool unmount(int id) {
  Registry& r = registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (auto it = r.mounts.begin(); it != r.mounts.end(); ++it) {
    if ((*it)->id == id) {
      if ((*it)->zip) {
        mz_zip_reader_end((*it)->zip.get());
      }
      r.mounts.erase(it);
      return true;
    }
  }
  return false;
}

std::optional<std::vector<std::uint8_t>> read(const std::string& path, std::string& error) {
  if (!safe_path(path)) {
    error = "unsafe resource path: " + path;
    return std::nullopt;
  }
  for (const auto& m : snapshot()) {
    if (m->zip) {
      std::lock_guard<std::mutex> lock(m->zip_mutex);
      const int index = mz_zip_reader_locate_file(m->zip.get(), path.c_str(), nullptr, 0);
      if (index < 0) {
        continue;
      }
      mz_zip_archive_file_stat st;
      if (!mz_zip_reader_file_stat(m->zip.get(), static_cast<mz_uint>(index), &st) ||
          st.m_is_directory || st.m_uncomp_size > kMaxEntryBytes) {
        continue;
      }
      std::vector<std::uint8_t> out(static_cast<std::size_t>(st.m_uncomp_size));
      if (!out.empty() &&
          !mz_zip_reader_extract_to_mem(m->zip.get(), static_cast<mz_uint>(index), out.data(),
                                        out.size(), 0)) {
        error = "corrupt entry: " + path;
        return std::nullopt;
      }
      return out;
    }
    const std::filesystem::path file = std::filesystem::path(m->dir) / path;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) {
      continue;
    }
    const auto size = std::filesystem::file_size(file, ec);
    if (ec || size > kMaxEntryBytes) {
      continue;
    }
    std::ifstream in(file, std::ios::binary);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(size));
    if (!out.empty() && !in.read(reinterpret_cast<char*>(out.data()),
                                 static_cast<std::streamsize>(out.size()))) {
      continue;
    }
    return out;
  }
  error = "resource not found: " + path;
  return std::nullopt;
}

bool exists(const std::string& path) {
  std::string ignored;
  return read(path, ignored).has_value();
}

}  // namespace dg::res
