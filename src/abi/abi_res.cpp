// Resource packs at the C ABI (ABI 0.8): mounting, reading, icons, themes.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <cstdint>
#include <string>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"
#include "drawgui/theme/token_ids.generated.h"
#include "res/respack.h"

namespace dg::abi {
namespace {

std::int32_t mount_result(int id, const std::string& error, const char* fn) {
  if (id <= 0) {
    set_last_error(std::string(fn) + ": " + error);
    return DG_ERR_INVALID_ARGUMENT;
  }
  return id;
}

// A text file "location": a pack-relative path (dg_res_read: mounts by priority, then the
// builtin pack), else a file-system path. Absolute / `..` paths can only be file-system paths.
constexpr std::uintmax_t kMaxTextFileBytes = 1U << 20;  // same cap as an external theme.json

enum class LocResult { kOk, kMissing, kTooBig, kBad };

LocResult read_location(const char* location, std::string& out, std::string& error) {
  if (location == nullptr || *location == '\0') {
    error = "empty location";
    return LocResult::kBad;
  }
  if (dg::res::safe_path(location)) {
    std::string e;
    if (auto data = dg::res::read(location, e)) {
      if (data->size() > kMaxTextFileBytes) {
        error = std::string(location) + ": exceeds 1 MiB";
        return LocResult::kTooBig;
      }
      out.assign(reinterpret_cast<const char*>(data->data()), data->size());
      return LocResult::kOk;
    }
  }
  std::error_code ec;
  const std::filesystem::path path(location);
  if (!std::filesystem::is_regular_file(path, ec)) {
    error = std::string(location) + ": not found";
    return LocResult::kMissing;
  }
  const std::uintmax_t size = std::filesystem::file_size(path, ec);
  if (ec) {
    error = std::string(location) + ": unreadable";
    return LocResult::kBad;
  }
  if (size > kMaxTextFileBytes) {
    error = std::string(location) + ": exceeds 1 MiB";
    return LocResult::kTooBig;
  }
  std::ifstream in(path, std::ios::binary);
  out.assign(static_cast<std::size_t>(size), '\0');
  if (!in.read(out.data(), static_cast<std::streamsize>(size))) {
    error = std::string(location) + ": unreadable";
    return LocResult::kBad;
  }
  return LocResult::kOk;
}

std::int32_t loc_code(LocResult r) {
  return r == LocResult::kMissing ? DG_ERR_NOT_FOUND : DG_ERR_INVALID_ARGUMENT;
}

}  // namespace

std::int32_t res_exists(dg_app_t* /*app*/, const char* location) {
  if (location == nullptr || *location == '\0') {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string text;
  std::string error;
  const LocResult r = read_location(location, text, error);
  return r == LocResult::kMissing ? 0 : 1;  // present (even if over the cap): the load reports why
}

std::int32_t app_load_stylesheet_file(dg_app_t* app, const char* location, std::int32_t layer) {
  std::string text;
  std::string error;
  const LocResult r = read_location(location, text, error);
  if (r != LocResult::kOk) {
    set_last_error("dg_app_load_stylesheet_file: " + error);
    return loc_code(r);
  }
  return app_load_stylesheet(app, text.c_str(), layer);
}

std::int32_t app_set_tokens_file(dg_app_t* app, const char* location) {
  std::string text;
  std::string error;
  const LocResult r = read_location(location, text, error);
  if (r != LocResult::kOk) {
    set_last_error("dg_app_set_tokens_file: " + error);
    return loc_code(r);
  }
  return app_set_tokens(app, text.data(), static_cast<std::uint32_t>(text.size()));
}

std::int32_t app_clear_stylesheets(dg_app_t* app, std::int32_t layer) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (layer < DG_STYLE_LAYER_DEFAULT || layer > DG_STYLE_LAYER_APP) {
    set_last_error("unknown style layer");
    return DG_ERR_INVALID_ARGUMENT;
  }
  impl->app.clear_stylesheets(layer);
  return DG_ERR_OK;
}

std::int32_t app_apply_theme_pair(dg_app_t* app, const char* location) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (location == nullptr || *location == '\0') {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string base = location;
  while (base.size() > 1 && (base.back() == '/' || base.back() == '\\')) {
    base.pop_back();
  }
  std::string tokens;
  std::string css;
  std::string e1;
  std::string e2;
  const LocResult rt = read_location((base + "/theme.json").c_str(), tokens, e1);
  const LocResult rc = read_location((base + "/user.css").c_str(), css, e2);
  if (rt == LocResult::kMissing && rc == LocResult::kMissing) {
    set_last_error("dg_app_apply_theme_pair: neither theme.json nor user.css under " + base);
    return DG_ERR_NOT_FOUND;
  }
  for (const auto& [r, e] : {std::pair{rt, e1}, std::pair{rc, e2}}) {
    if (r != LocResult::kOk && r != LocResult::kMissing) {
      set_last_error("dg_app_apply_theme_pair: " + e);
      return DG_ERR_INVALID_ARGUMENT;  // nothing was changed
    }
  }
  impl->app.clear_tokens();
  impl->app.clear_stylesheets(DG_STYLE_LAYER_THEME);
  std::int32_t result = DG_ERR_OK;
  if (rt == LocResult::kOk) {
    result = app_set_tokens(app, tokens.data(), static_cast<std::uint32_t>(tokens.size()));
  }
  if (rc == LocResult::kOk) {
    const std::int32_t r = app_load_stylesheet(app, css.c_str(), DG_STYLE_LAYER_THEME);
    if (result == DG_ERR_OK) {
      result = r;
    }
  }
  return result;
}

std::int32_t app_get_token_color(dg_app_t* app, std::uint32_t token_id, std::uint32_t* out_argb) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (out_argb == nullptr || token_id > 0xFFFFU) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const std::optional<dg::Color> color = impl->app.token_color(static_cast<std::uint16_t>(token_id));
  if (!color.has_value()) {
    return DG_ERR_NOT_FOUND;
  }
  *out_argb = color->argb();
  return DG_ERR_OK;
}

std::int32_t app_clear_tokens(dg_app_t* app) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  impl->app.clear_tokens();
  return DG_ERR_OK;
}

std::int32_t res_mount_file(const char* path, std::int32_t priority) {
  if (path == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string error;
  const int id = dg::res::mount_file(path, priority, error);
  return mount_result(id, error, "dg_res_mount_file");
}

std::int32_t res_mount_memory(const void* bytes, std::uint32_t len, std::int32_t priority) {
  std::string error;
  const int id = dg::res::mount_memory(bytes, len, priority, error);
  return mount_result(id, error, "dg_res_mount_memory");
}

std::int32_t res_mount_dir(const char* dir, std::int32_t priority) {
  if (dir == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string error;
  const int id = dg::res::mount_dir(dir, priority, error);
  return mount_result(id, error, "dg_res_mount_dir");
}

std::int32_t res_unmount(std::int32_t mount_id) {
  return dg::res::unmount(mount_id) ? DG_ERR_OK : DG_ERR_INVALID_ARGUMENT;
}

std::int32_t res_read(dg_app_t* /*app*/, const char* path, char* buf, std::uint32_t cap,
                      std::uint32_t* out_len) {
  if (path == nullptr || (cap > 0 && buf == nullptr)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string error;
  if (!dg::res::safe_path(path)) {
    set_last_error("dg_res_read: unsafe path");
    return DG_ERR_INVALID_ARGUMENT;
  }
  auto data = dg::res::read(path, error);
  if (!data) {
    set_last_error("dg_res_read: " + error);
    return DG_ERR_NOT_FOUND;
  }
  if (out_len != nullptr) {
    *out_len = static_cast<std::uint32_t>(data->size());
  }
  const std::size_t n = data->size() < cap ? data->size() : cap;
  if (n > 0) {
    std::copy_n(data->data(), n, reinterpret_cast<std::uint8_t*>(buf));
  }
  return DG_ERR_OK;
}

std::int32_t app_load_icon(dg_app_t* app, const char* name, const char* style,
                           std::uint32_t svg_tint_argb) {
  if (name == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string set = "fluent";
  std::string icon = name;
  const std::size_t slash = icon.find('/');
  if (slash != std::string::npos) {
    set = icon.substr(0, slash);
    icon = icon.substr(slash + 1);
  }
  std::string st = (style == nullptr || *style == '\0') ? "regular" : style;
  if (set.empty() || icon.empty()) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::string error;
  auto data = dg::res::read("icons/" + set + "/" + st + "/" + icon + ".svg", error);
  if (!data && st != "regular") {
    data = dg::res::read("icons/" + set + "/regular/" + icon + ".svg", error);
  }
  if (!data) {
    set_last_error("dg_app_load_icon: " + error);
    return error.rfind("unsafe", 0) == 0 ? DG_ERR_INVALID_ARGUMENT : DG_ERR_NOT_FOUND;
  }
  return app_load_image(app, data->data(), static_cast<std::uint32_t>(data->size()),
                        svg_tint_argb);
}

dg_theme_t* theme_load_pack(dg_app_t* app, const char* name, dg_theme_err* err) {
  if (name == nullptr) {
    set_last_error("dg_theme_load_pack: name must not be null");
    return nullptr;
  }
  std::string error;
  auto data = dg::res::read(std::string("themes/") + name + "/theme.json", error);
  if (!data) {
    set_last_error("dg_theme_load_pack: " + error);
    return nullptr;
  }
  return theme_load_memory(app, reinterpret_cast<const char*>(data->data()),
                           static_cast<std::uint32_t>(data->size()), nullptr, err);
}

}  // namespace dg::abi
