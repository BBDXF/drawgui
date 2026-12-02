#include <cstdint>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "res/respack.h"

namespace {
std::string read_res(const char* path, int32_t* status) {
  uint32_t len = 0;
  *status = dg_res_read(nullptr, path, nullptr, 0, &len);
  if (*status != DG_ERR_OK) return {};
  std::string s(len, '\0');
  *status = dg_res_read(nullptr, path, s.data(), len, &len);
  return s;
}
}  // namespace

TEST_SUITE("resource packs") {
  TEST_CASE("safe_path rejects traversal and absolute paths") {
    CHECK(dg::res::safe_path("icons/fluent/regular/add.svg"));
    CHECK_FALSE(dg::res::safe_path("../a"));
    CHECK_FALSE(dg::res::safe_path("a/../b"));
    CHECK_FALSE(dg::res::safe_path("/a"));
    CHECK_FALSE(dg::res::safe_path("C:/a"));
    CHECK_FALSE(dg::res::safe_path("a\\b"));
    CHECK_FALSE(dg::res::safe_path("a//b"));
    CHECK_FALSE(dg::res::safe_path(""));
  }

  TEST_CASE("the builtin pack is always readable") {
    int32_t st = 0;
    const std::string theme = read_res("themes/fluent2/theme.json", &st);
    CHECK(st == DG_ERR_OK);
    CHECK(!theme.empty());
    read_res("icons/fluent/regular/add.svg", &st);
    CHECK(st == DG_ERR_OK);
    read_res("nope", &st);
    CHECK(st == DG_ERR_NOT_FOUND);
    read_res("../x", &st);
    CHECK(st == DG_ERR_INVALID_ARGUMENT);
  }

  TEST_CASE("garbage is not mountable; a bad id is not unmountable") {
    const char junk[] = "not a zip at all";
    CHECK(dg_res_mount_memory(junk, sizeof junk, 0) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_res_mount_file("/definitely/missing.dgpack", 0) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_res_unmount(123456) == DG_ERR_INVALID_ARGUMENT);
  }
}
