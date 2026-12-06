// drawgui_pack - builds and bundles drawgui resource packs.
//   drawgui_pack build <dir> -o app.dgpack [--bytecode]
//   drawgui_pack bundle --runtime <exe> --pack <pack> -o <out>
//   drawgui_pack embed <pack> -o <file.c> [--symbol <name>]
//   drawgui_pack list <pack>
// A pack is a plain zip with manifest.json at its root (see doc/resource-packs.md).
#include <quickjs.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "miniz.h"
#include "ts_bundle.h"

namespace fs = std::filesystem;

namespace {

int fail(const std::string& msg) {
  std::fprintf(stderr, "drawgui_pack: %s\n", msg.c_str());
  return 1;
}

bool read_file(const fs::path& p, std::string* out) {
  std::ifstream in(p, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool unsafe(const std::string& rel) {
  if (rel.empty() || rel[0] == '/' || rel.find('\\') != std::string::npos || (rel.size() > 1 && rel[1] == ':'))
    return true;
  size_t start = 0;
  while (start <= rel.size()) {
    size_t end = rel.find('/', start);
    if (end == std::string::npos) end = rel.size();
    const std::string seg = rel.substr(start, end - start);
    if (seg.empty() || seg == "." || seg == "..") return true;
    start = end + 1;
  }
  return false;
}

bool has_ext(const std::string& n, const char* ext) {
  const size_t l = std::strlen(ext);
  return n.size() >= l && n.compare(n.size() - l, l, ext) == 0;
}

// Compile-only: imports are not followed, so any import resolves to an empty stand-in.
char* stub_normalize(JSContext* ctx, const char*, const char* name, void*) { return js_strdup(ctx, name); }
JSModuleDef* stub_loader(JSContext* ctx, const char* name, void*) {
  return JS_NewCModule(ctx, name, [](JSContext*, JSModuleDef*) { return 0; });
}

// Compiles a module to bytecode: "DGBC" + JS_WriteObject.
bool compile_bytecode(JSContext* ctx, const std::string& src, const std::string& name, std::string* out,
                      std::string* err) {
  JSValue f = JS_Eval(ctx, src.c_str(), src.size(), name.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(f)) {
    JSValue exc = JS_GetException(ctx);
    const char* s = JS_ToCString(ctx, exc);
    *err = s ? s : "compile error";
    if (s) JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, exc);
    return false;
  }
  size_t size = 0;
  uint8_t* buf = JS_WriteObject(ctx, &size, f, JS_WRITE_OBJ_BYTECODE);
  JS_FreeValue(ctx, f);
  if (!buf) {
    *err = "JS_WriteObject failed";
    return false;
  }
  out->assign("DGBC", 4);
  out->append(reinterpret_cast<const char*>(buf), size);
  js_free(ctx, buf);
  return true;
}

int cmd_build(const std::vector<std::string>& a) {
  std::string dir, out;
  bool bytecode = false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i] == "-o" && i + 1 < a.size()) out = a[++i];
    else if (a[i] == "--bytecode") bytecode = true;
    else if (dir.empty()) dir = a[i];
    else return fail("unexpected argument " + a[i]);
  }
  if (dir.empty() || out.empty()) return fail("usage: build <dir> -o app.dgpack [--bytecode]");
  if (!fs::is_directory(dir)) return fail("not a directory: " + dir);
  if (!fs::is_regular_file(fs::path(dir) / "manifest.json")) return fail("missing manifest.json in " + dir);

  fs::path stage;
  {
    const std::string main_rel = dgts::manifest_main(fs::path(dir) / "manifest.json");
    if (dgts::is_ts(main_rel)) {
      std::string err;
      const std::string esb = dgts::find_esbuild(&err);
      if (esb.empty()) return fail(err);
      stage = fs::temp_directory_path() / ("drawgui_pack_stage_" + std::to_string(std::hash<std::string>{}(fs::absolute(dir).string())));
      if (!dgts::stage_dir(esb, dir, main_rel, stage, &err)) return fail(err);
      dir = stage.string();
    }
  }
  std::vector<std::pair<std::string, fs::path>> files;
  for (auto it = fs::recursive_directory_iterator(dir); it != fs::recursive_directory_iterator(); ++it) {
    if (!it->is_regular_file()) continue;
    const std::string rel = fs::relative(it->path(), dir).generic_string();
    if (unsafe(rel)) return fail("unsafe path: " + rel);
    files.emplace_back(rel, it->path());
  }
  std::sort(files.begin(), files.end());

  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  if (bytecode) {
    rt = JS_NewRuntime();
    ctx = rt ? JS_NewContext(rt) : nullptr;
    if (!ctx) return fail("cannot create a QuickJS context");
    JS_SetModuleLoaderFunc(rt, stub_normalize, stub_loader, nullptr);
  }
  mz_zip_archive zip;
  std::memset(&zip, 0, sizeof zip);
  const std::string tmp = out + ".tmp";
  if (!mz_zip_writer_init_file(&zip, tmp.c_str(), 0)) return fail("cannot write " + tmp);
  int rc = 0;
  for (const auto& [rel, path] : files) {
    std::string data;
    if (!read_file(path, &data)) {
      rc = fail("cannot read " + path.string());
      break;
    }
    if (bytecode && (has_ext(rel, ".js") || has_ext(rel, ".mjs"))) {
      std::string bc, err;
      if (!compile_bytecode(ctx, data, rel, &bc, &err)) {
        rc = fail(rel + ": " + err);
        break;
      }
      data = std::move(bc);
    }
    if (!mz_zip_writer_add_mem(&zip, rel.c_str(), data.data(), data.size(), MZ_BEST_COMPRESSION)) {
      rc = fail("zip error adding " + rel);
      break;
    }
  }
  if (rc == 0 && (!mz_zip_writer_finalize_archive(&zip))) rc = fail("zip finalize failed");
  mz_zip_writer_end(&zip);
  if (ctx) JS_FreeContext(ctx);
  if (rt) JS_FreeRuntime(rt);
  if (rc != 0) {
    fs::remove(tmp);
    return rc;
  }
  std::error_code ec;
  fs::rename(tmp, out, ec);
  if (ec) return fail("cannot rename to " + out);
  if (!stage.empty()) fs::remove_all(stage, ec);
  std::printf("%s: %zu files, %ju bytes%s\n", out.c_str(), files.size(),
              static_cast<uintmax_t>(fs::file_size(out)), bytecode ? " (bytecode)" : "");
  return 0;
}

bool is_zip(const std::string& d) { return d.size() >= 4 && std::memcmp(d.data(), "PK", 2) == 0; }

int cmd_bundle(const std::vector<std::string>& a) {
  std::string runtime, pack, out;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i] == "--runtime" && i + 1 < a.size()) runtime = a[++i];
    else if (a[i] == "--pack" && i + 1 < a.size()) pack = a[++i];
    else if (a[i] == "-o" && i + 1 < a.size()) out = a[++i];
    else return fail("unexpected argument " + a[i]);
  }
  if (runtime.empty() || pack.empty() || out.empty())
    return fail("usage: bundle --runtime <exe> --pack <pack> -o <out>");
  std::string exe, zip;
  if (!read_file(runtime, &exe)) return fail("cannot read " + runtime);
  if (!read_file(pack, &zip) || !is_zip(zip)) return fail("not a pack (zip): " + pack);
  if (exe.size() >= 16 && std::memcmp(exe.data() + exe.size() - 8, "DGPACK01", 8) == 0)
    return fail(runtime + " already has a pack appended");
  std::error_code ec;
  fs::copy_file(runtime, out, fs::copy_options::overwrite_existing, ec);  // keeps permissions
  if (ec) return fail("cannot create " + out);
  std::ofstream o(out, std::ios::binary | std::ios::app);
  o.write(zip.data(), static_cast<std::streamsize>(zip.size()));
  char trailer[16];
  uint64_t n = zip.size();
  for (int i = 0; i < 8; ++i) trailer[i] = static_cast<char>((n >> (8 * i)) & 0xff);
  std::memcpy(trailer + 8, "DGPACK01", 8);
  o.write(trailer, 16);
  if (!o) return fail("write failed: " + out);
  std::printf("%s: runtime %zu + pack %zu bytes\n", out.c_str(), exe.size(), zip.size());
  return 0;
}

int cmd_embed(const std::vector<std::string>& a) {
  std::string pack, out, symbol = "dg_pack";
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i] == "-o" && i + 1 < a.size()) out = a[++i];
    else if (a[i] == "--symbol" && i + 1 < a.size()) symbol = a[++i];
    else if (pack.empty()) pack = a[i];
    else return fail("unexpected argument " + a[i]);
  }
  std::string zip;
  if (pack.empty() || out.empty()) return fail("usage: embed <pack> -o <file.c> [--symbol name]");
  if (!read_file(pack, &zip) || !is_zip(zip)) return fail("not a pack (zip): " + pack);
  std::string text = "/* generated by drawgui_pack embed - do not edit */\n";
  text += "const unsigned char " + symbol + "_data[] = {\n";
  char tmp[8];
  for (size_t i = 0; i < zip.size(); ++i) {
    std::snprintf(tmp, sizeof tmp, "%u,", static_cast<unsigned>(static_cast<unsigned char>(zip[i])));
    text += tmp;
    if (i % 32 == 31) text += '\n';
  }
  text += "0};\nconst unsigned long " + symbol + "_size = " + std::to_string(zip.size()) + "ul;\n";
  std::string old;
  if (read_file(out, &old) && old == text) return 0;
  std::ofstream o(out, std::ios::binary);
  o << text;
  return o ? 0 : fail("cannot write " + out);
}

int cmd_list(const std::vector<std::string>& a) {
  if (a.size() != 1) return fail("usage: list <pack>");
  mz_zip_archive zip;
  std::memset(&zip, 0, sizeof zip);
  if (!mz_zip_reader_init_file(&zip, a[0].c_str(), 0)) return fail("not a zip: " + a[0]);
  for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
    mz_zip_archive_file_stat st;
    if (mz_zip_reader_file_stat(&zip, i, &st)) std::printf("%10llu  %s\n", static_cast<unsigned long long>(st.m_uncomp_size), st.m_filename);
  }
  mz_zip_reader_end(&zip);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr,
                 "usage: drawgui_pack build <dir> -o app.dgpack [--bytecode]\n"
                 "       drawgui_pack bundle --runtime <exe> --pack <pack> -o <out>\n"
                 "       drawgui_pack embed <pack> -o <file.c> [--symbol <name>]\n"
                 "       drawgui_pack list <pack>\n");
    return 2;
  }
  const std::string cmd = argv[1];
  std::vector<std::string> args(argv + 2, argv + argc);
  if (cmd == "build") return cmd_build(args);
  if (cmd == "bundle") return cmd_bundle(args);
  if (cmd == "embed") return cmd_embed(args);
  if (cmd == "list") return cmd_list(args);
  std::fprintf(stderr, "drawgui_pack: unknown command %s\n", cmd.c_str());
  return 2;
}
