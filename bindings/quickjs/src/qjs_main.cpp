// drawgui_qjs - command-line host: a thin main over libdrawgui_js.
//   drawgui_qjs [--verify] script.js [args...]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "drawgui/js/drawgui_js.h"

#ifdef _WIN32
#include <stdlib.h>
#endif

int main(int argc, char** argv) {
  std::vector<std::string> rest;
  bool verify = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verify") == 0 && rest.empty()) {
      verify = true;
    } else {
      rest.emplace_back(argv[i]);
    }
  }
  if (rest.empty()) {
    std::fprintf(stderr, "usage: drawgui_qjs [--verify] script.js [args...]\n");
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
  for (const std::string& s : rest) av.push_back(s.c_str());
  dgjs_t* js = dgjs_new(static_cast<int>(av.size()), av.data());
  if (!js) return 2;
  if (dgjs_run_file(js, av[0]) != 0) {
    std::fprintf(stderr, "drawgui_qjs: cannot read %s\n", av[0]);
    dgjs_free(js);
    return 2;
  }
  const int code = dgjs_run(js);
  dgjs_free(js);
  return code;
}
