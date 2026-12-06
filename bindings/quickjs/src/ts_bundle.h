// ts_bundle.h - shared TypeScript staging for drawgui_pack / drawgui_qjs (esbuild, user-installed).
// Same flags as cmake/DrawguiTsStage.cmake.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace dgts {
namespace fs = std::filesystem;

inline bool is_ts(const std::string& p) {
  const std::string e = fs::path(p).extension().string();
  return e == ".ts" || e == ".mts" || e == ".cts" || e == ".tsx" || e == ".jsx";
}
inline std::string quote(const std::string& s) { return "\"" + s + "\""; }

// DRAWGUI_ESBUILD env, else "esbuild" from PATH. Empty + *err when missing.
inline std::string find_esbuild(std::string* err) {
  if (const char* e = std::getenv("DRAWGUI_ESBUILD"); e && *e) return e;
#ifdef _WIN32
  const char* probe = "esbuild --version >nul 2>nul";
#else
  const char* probe = "esbuild --version >/dev/null 2>&1";
#endif
  if (std::system(probe) == 0) return "esbuild";
  *err = "TypeScript entry needs esbuild: install it (npm i -g esbuild) or set DRAWGUI_ESBUILD to its path";
  return {};
}

inline std::string js_name(const std::string& ts) {
  fs::path p(ts);
  p.replace_extension(".js");
  return p.generic_string();
}

inline bool bundle(const std::string& esbuild, const std::string& entry, const std::string& outfile, std::string* err) {
  const std::string cmd = quote(esbuild) + " " + quote(entry) +
      " --bundle --format=esm --platform=neutral --target=es2023 --keep-names --legal-comments=none"
      " --log-level=warning --jsx=automatic --jsx-import-source=drawgui --external:drawgui --external:drawgui/* --external:dg --outfile=" + quote(outfile);
#ifdef _WIN32
  const std::string full = "\"" + cmd + "\"";
#else
  const std::string& full = cmd;
#endif
  if (std::system(full.c_str()) != 0) {
    *err = "esbuild failed for " + entry;
    return false;
  }
  return true;
}

// Naive extraction of manifest "main" value; empty when absent.
inline std::string manifest_main(const fs::path& manifest) {
  std::ifstream f(manifest, std::ios::binary);
  std::stringstream ss; ss << f.rdbuf();
  const std::string s = ss.str();
  size_t k = s.find("\"main\"");
  if (k == std::string::npos) return {};
  k = s.find('"', s.find(':', k) + 1);
  if (k == std::string::npos) return {};
  const size_t e = s.find('"', k + 1);
  return e == std::string::npos ? std::string() : s.substr(k + 1, e - k - 1);
}

// Copies src to stage (minus ts sources, node_modules, .git, tsconfig.json), bundles `entry`
// (relative to src) and rewrites manifest main.
inline bool stage_dir(const std::string& esbuild, const fs::path& src, const std::string& entry,
                      const fs::path& stage, std::string* err) {
  std::error_code ec;
  fs::remove_all(stage, ec);
  fs::create_directories(stage, ec);
  for (auto it = fs::recursive_directory_iterator(src); it != fs::recursive_directory_iterator(); ++it) {
    const std::string n = it->path().filename().string();
    if (it->is_directory() && (n == "node_modules" || n == ".git")) { it.disable_recursion_pending(); continue; }
    if (!it->is_regular_file()) continue;
    const std::string rel = fs::relative(it->path(), src).generic_string();
    if (is_ts(rel) || rel == "tsconfig.json") continue;
    fs::create_directories((stage / rel).parent_path(), ec);
    fs::copy_file(it->path(), stage / rel, fs::copy_options::overwrite_existing, ec);
  }
  const std::string outjs = js_name(entry);
  fs::create_directories((stage / outjs).parent_path(), ec);
  if (!bundle(esbuild, (src / entry).string(), (stage / outjs).string(), err)) return false;
  std::ifstream f(src / "manifest.json", std::ios::binary);
  if (f) {
    std::stringstream ss; ss << f.rdbuf();
    std::string m = ss.str();
    size_t k = m.find("\"main\"");
    if (k != std::string::npos) {
      k = m.find('"', m.find(':', k) + 1);
      const size_t e = m.find('"', k + 1);
      m.replace(k + 1, e - k - 1, outjs);
    }
    std::ofstream(stage / "manifest.json", std::ios::binary) << m;
  }
  return true;
}
}  // namespace dgts
