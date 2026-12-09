// drawgui_qjs - command-line host: a thin main over libdrawgui_js.
//   drawgui_qjs [--verify] script.js [args...]
//   drawgui_qjs [--verify] --pack app.dgpack|dir [args...]   run the pack's manifest "main"
// A pack appended to this executable (drawgui_pack bundle) is mounted at startup and its
// "main" runs; every command-line argument is then an argument of the app.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <limits>
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "drawgui/abi/drawgui.h"
#include "drawgui/js/drawgui_js.h"
#include "ts_bundle.h"

#ifndef _WIN32
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <thread>
#endif

#ifdef _WIN32
#include <stdlib.h>
#ifdef DRAWGUI_QJS_GUI_SUBSYSTEM
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#endif

namespace {
namespace fs = std::filesystem;

// Bundles a TypeScript target (dir with manifest main .ts, or a .ts file) into `stage`.
// On success *out is the replacement target: a pack dir (*is_pack) or a script path.
// Returns 0 = ok, 1 = not TypeScript (target untouched), 2 = error.
int prepare_ts(const std::string& target, const fs::path& stage, std::string* out, bool* is_pack) {
  std::string err;
  if (fs::is_directory(target)) {
    const std::string m = dgts::manifest_main(fs::path(target) / "manifest.json");
    if (!dgts::is_ts(m)) return 1;
    const std::string esb = dgts::find_esbuild(&err);
    if (esb.empty() || !dgts::stage_dir(esb, target, m, stage, &err)) {
      std::fprintf(stderr, "drawgui_qjs: %s\n", err.c_str());
      return 2;
    }
    *out = stage.string();
    *is_pack = true;
    return 0;
  }
  if (!dgts::is_ts(target)) return 1;
  const std::string esb = dgts::find_esbuild(&err);
  std::error_code ec;
  fs::create_directories(stage, ec);
  const std::string js = (stage / "main.js").string();
  if (esb.empty() || !dgts::bundle(esb, target, js, &err)) {
    std::fprintf(stderr, "drawgui_qjs: %s\n", err.c_str());
    return 2;
  }
  *out = js;
  *is_pack = false;
  return 0;
}

#ifndef _WIN32
long long newest_mtime(const std::string& target) {
  long long best = std::numeric_limits<long long>::min();
  auto touch = [&](const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (!ec) best = std::max<long long>(best, t.time_since_epoch().count());
  };
  if (!fs::is_directory(target)) {
    touch(fs::path(target).parent_path().empty() ? fs::path(".") : fs::path(target).parent_path());
    for (auto& e : fs::directory_iterator(fs::path(target).parent_path().empty() ? "." : fs::path(target).parent_path()))
      if (e.is_regular_file()) touch(e.path());
    return best;
  }
  for (auto it = fs::recursive_directory_iterator(target); it != fs::recursive_directory_iterator(); ++it) {
    const std::string n = it->path().filename().string();
    if (it->is_directory() && (n == "node_modules" || n == ".git")) { it.disable_recursion_pending(); continue; }
    if (it->is_regular_file()) touch(it->path());
  }
  return best;
}

// Rebuild + restart loop: each iteration bundles, forks the app (re-exec of this binary), and
// restarts on source change.
int watch(const char* self, const std::string& target, const std::vector<std::string>& extra, bool verify) {
  const fs::path stage = fs::temp_directory_path() / ("drawgui_qjs_watch_" + std::to_string(getpid()));
  pid_t child = -1;
  long long seen = -1;
  for (;;) {
    const long long m = newest_mtime(target);
    if (m != seen) {
      if (child > 0) {
        std::fprintf(stderr, "[drawgui_qjs] change detected, restarting\n");
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        child = -1;
      } else {
        std::fprintf(stderr, "[drawgui_qjs] watching %s\n", target.c_str());
      }
      seen = m;
      std::string run;
      bool is_pack = false;
      int r = prepare_ts(target, stage, &run, &is_pack);
      if (r == 1) { run = target; is_pack = fs::is_directory(target); }
      if (r != 2) {
        std::fprintf(stderr, "[drawgui_qjs] rebuilt, starting app\n");
        child = fork();
        if (child == 0) {
          std::vector<std::string> a{self};
          if (verify) a.push_back("--verify");
          if (is_pack) a.push_back("--pack");
          a.push_back(run);
          for (auto& e : extra) a.push_back(e);
          std::vector<char*> av;
          for (auto& s : a) av.push_back(const_cast<char*>(s.c_str()));
          av.push_back(nullptr);
          execv(self, av.data());
          _exit(127);
        }
      }
    }
    if (child > 0) {
      int st = 0;
      if (waitpid(child, &st, WNOHANG) == child) {
        std::fprintf(stderr, "[drawgui_qjs] app exited; waiting for changes\n");
        child = -1;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
}
#endif
}  // namespace

#ifdef DRAWGUI_QJS_GUI_SUBSYSTEM
// drawgui_qjsw (GUI subsystem): no console window of its own. When started from a terminal, attach to
// the parent console and reopen stdout/stderr only if they are not already valid (redirected/piped).
static void attach_parent_console() {
  auto invalid = [](DWORD id) {
    HANDLE h = GetStdHandle(id);
    return h == nullptr || h == INVALID_HANDLE_VALUE;
  };
  const bool no_out = invalid(STD_OUTPUT_HANDLE);
  const bool no_err = invalid(STD_ERROR_HANDLE);
  if (!no_out && !no_err) return;
  if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
  FILE* f = nullptr;
  if (no_out && freopen_s(&f, "CONOUT$", "w", stdout) == 0) setvbuf(stdout, nullptr, _IONBF, 0);
  if (no_err && freopen_s(&f, "CONOUT$", "w", stderr) == 0) setvbuf(stderr, nullptr, _IONBF, 0);
}
#endif

int main(int argc, char** argv) {
#ifdef DRAWGUI_QJS_GUI_SUBSYSTEM
  attach_parent_console();
#endif
  std::vector<std::string> rest;
  bool verify = false;
  bool watch_mode = false;
  std::string pack;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--watch") == 0 && rest.empty() && pack.empty()) {
      watch_mode = true;
    } else if (std::strcmp(argv[i], "--verify") == 0 && rest.empty() && pack.empty()) {
      verify = true;
    } else if (std::strcmp(argv[i], "--pack") == 0 && rest.empty() && pack.empty() && i + 1 < argc) {
      pack = argv[++i];
    } else {
      rest.emplace_back(argv[i]);
    }
  }
  if (watch_mode) {
#ifndef _WIN32
    if (rest.empty()) {
      std::fprintf(stderr, "usage: drawgui_qjs --watch <dir|main.ts> [args...]\n");
      return 2;
    }
    std::vector<std::string> extra(rest.begin() + 1, rest.end());
    return watch(argv[0], rest[0], extra, verify);
#else
    std::fprintf(stderr, "drawgui_qjs: --watch is not supported on Windows\n");
    return 2;
#endif
  }
  fs::path stage_to_clean;
  if (pack.empty() && !rest.empty() && (dgts::is_ts(rest[0]) || fs::is_directory(rest[0]))) {
    const fs::path stage = fs::temp_directory_path() / ("drawgui_qjs_run_" + std::to_string(std::hash<std::string>{}(rest[0])) + "_" +
                                                        std::to_string(static_cast<long long>(std::time(nullptr))));
    std::string out;
    bool is_pack = false;
    const int r = prepare_ts(rest[0], stage, &out, &is_pack);
    if (r == 2) return 2;
    if (r == 0) {
      stage_to_clean = stage;
      if (is_pack) { pack = out; rest.erase(rest.begin()); } else rest[0] = out;
    } else if (fs::is_directory(rest[0])) {
      pack = rest[0];
      rest.erase(rest.begin());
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
  if (!stage_to_clean.empty()) {
    std::error_code ec;
    fs::remove_all(stage_to_clean, ec);
  }
  return code;
}
