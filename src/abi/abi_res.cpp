// Resource packs at the C ABI (ABI 0.8): mounting, reading, icons, themes.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "abi_impl.h"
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

}  // namespace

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
