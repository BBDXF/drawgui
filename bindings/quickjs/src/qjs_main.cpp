// drawgui_qjs - command-line host: a thin main over libdrawgui_js.
//   drawgui_qjs [--verify] script.js [args...]
//   drawgui_qjs [--verify] --pack app.dgpack|dir [args...]   run the pack's manifest "main"
// A pack appended to this executable (drawgui_pack bundle) is mounted at startup and its
// "main" runs; every command-line argument is then an argument of the app.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "drawgui/abi/drawgui.h"
#include "drawgui/js/drawgui_js.h"

#ifdef _WIN32
#include <stdlib.h>
#endif

int main(int argc, char** argv) {
  std::vector<std::string> rest;
  bool verify = false;
  std::string pack;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verify") == 0 && rest.empty() && pack.empty()) {
      verify = true;
    } else if (std::strcmp(argv[i], "--pack") == 0 && rest.empty() && pack.empty() && i + 1 < argc) {
      pack = argv[++i];
    } else {
      rest.emplace_back(argv[i]);
    }
  }
  const int embedded = pack.empty() ? dgjs_mount_embedded_pack(nullptr) : 0;
  const bool run_pack = embedded > 0 || !pack.empty();
  if (!pack.empty()) {
    const int id = std::filesystem::is_directory(pack) ? dg_res_mount_dir(pack.c_str(), 0)
                                                       : dg_res_mount_file(pack.c_str(), 0);
    if (id <= 0) {
      std::fprintf(stderr, "drawgui_qjs: cannot mount %s: %s\n", pack.c_str(), dg_last_error());
      return 2;
    }
  }
  if (rest.empty() && !run_pack) {
    std::fprintf(stderr, "usage: drawgui_qjs [--verify] script.js [args...]\n"
                         "       drawgui_qjs [--verify] --pack app.dgpack [args...]\n");
    return 2;
  }
  if (verify) {
#ifdef _WIN32
    _putenv_s("DG_VERIFY", "1");
    if (!std::getenv("SDL_VIDEODRIVER")) _putenv_s("SDL_VIDEODRIVER", "dummy");
#else
    setenv("DG_VERIFY", "1", 1);
    setenv("SDL_VIDEODRIVER", "dummy", 0);
#endif
  }
  std::vector<const char*> av;
  if (run_pack) av.push_back("main");  // argv[0] = the script by convention
  for (const std::string& s : rest) av.push_back(s.c_str());
  dgjs_t* js = dgjs_new(static_cast<int>(av.size()), av.data());
  if (!js) return 2;
  if (run_pack) {
    if (dgjs_run_pack_main(js) != 0) {
      dgjs_free(js);
      return 2;
    }
  } else if (dgjs_run_file(js, av[0]) != 0) {
    std::fprintf(stderr, "drawgui_qjs: cannot read %s\n", av[0]);
    dgjs_free(js);
    return 2;
  }
  const int code = dgjs_run(js);
  dgjs_free(js);
  return code;
}
