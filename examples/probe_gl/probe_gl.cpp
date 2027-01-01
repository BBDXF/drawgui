/*
 * examples/probe_gl/probe_gl.cpp - the standalone GPU presenter probe.
 *
 * This is the basis for the GPU->CPU fallback decision (and for whatever the
 * window_manager's presenter story becomes afterwards). It is deliberately
 * standalone: it links SDL3 and the prebuilt Skia (libskia2) directly and
 * touches neither drawgui nor its window_manager. Built only with
 * -DDRAWGUI_BUILD_GPU_PROBE=ON (off by default - it is a decision tool, not
 * part of the normal build).
 *
 * What it does, in order. Every step that can fail has its own exit code and
 * prints its failure with the step name, so a run that exits non-zero says
 * exactly which link of the chain broke:
 *
 *   1. SDL_Init(SDL_INIT_VIDEO).
 *   2. A 640x480 window with SDL_WINDOW_OPENGL.
 *   3. A GL context: GLES3 (ES profile) is tried first, desktop GL is the
 *      fallback. GL_VENDOR / GL_RENDERER / GL_VERSION are printed and
 *      software renderers (llvmpipe / softpipe / swrast) are flagged.
 *   4. A Skia Ganesh context: GrDirectContexts::MakeGL() over a GL interface.
 *      The interface is normally GrGLMakeNativeInterface(), but libskia2
 *      v0.1.1 (linux-x64) ships the "none" native-interface stub (always
 *      null), so the probe falls back to GrGLMakeAssembledGLESInterface() /
 *      GrGLMakeAssembledGLInterface() with SDL_GL_GetProcAddress as the
 *      resolver - and an egl* name filter on it, because Mesa's GLX dispatch
 *      stubs answer Skia's eglQueryString/eglGetCurrentDisplay probes with
 *      garbage and GrGLExtensions::init segfaults on the result (see the
 *      resolver comment below). (In this Skia - chrome/m153 - the factory
 *      namespace lives in gpu/ganesh/gl/GrGLDirectContext.h.)
 *   5. The window's FBO 0 is wrapped with SkSurfaces::WrapBackendRenderTarget,
 *      a rect + text are drawn, the context is flushed and submitted, the
 *      center pixel is read back and verified, the window is swapped, and a
 *      post-swap readback is printed for information.
 *   6. Hot-switch test 1 (GL -> SW): window A keeps its GL context and GL
 *      frame, and the windowing layer is asked for a software surface anyway
 *      (SDL_GetWindowSurface + SDL_UpdateWindowSurface over the live GL
 *      frame), then window A's GL pipeline is re-run to check the round
 *      trip. The offscreen driver's texture-framebuffer path presents
 *      through an SDL 2D renderer whose GL context becomes current - and on
 *      the WSLg D3D12 EGL stack window A's own context is then no longer
 *      makeable-current (EGL_BAD_CONTEXT), so the probe restores it with
 *      SDL_GL_MakeCurrent or, when that is rejected, recreates it, and
 *      verifies a bound canary GL object before drawing through it (on a
 *      genuine namespace reset the Ganesh context is rebuilt). A rejection
 *      here is a FINDING, not a failure: the direction is measured, not
 *      assumed, so it cannot mask tests 2 and 3.
 *   7. Hot-switch test 2 (SW -> GL, the expected-working configuration):
 *      window C is created WITH SDL_WINDOW_OPENGL but has no context yet,
 *      presents a software frame, and then - on the SAME window - gets
 *      SDL_GL_CreateContext, a second Ganesh context, a green rect, verify +
 *      swap. Every step of this chain has its own exit code (12-16).
 *   8. Hot-switch test 3 (control): window B is created WITHOUT the flag and
 *      presents a software frame; its SDL_GL_CreateContext attempt is a
 *      measurement. On current SDL the call checks the SDL_WINDOW_OPENGL
 *      flag itself and rejects the window - which is the finding: the flag
 *      must be set at window-creation time, a flagless window can never
 *      attach GL (it must be recreated with the flag).
 *
 * Exit codes:
 *
 *   0  everything passed (read the findings under the RESULT line)
 *   1  bad command line
 *   2  SDL_Init failed
 *   3  SDL_CreateWindow (the GL window) or its size query failed
 *   4  SDL_GL_CreateContext failed (both the ES and the desktop attempt)
 *   5  the GL string queries came back empty
 *   6  the GL interface assembly failed (native interface and the
 *      SDL-resolved assembled interface both null)
 *   7  GrDirectContexts::MakeGL() failed (window A)
 *   8  the FBO-0 wrap failed (window A)
 *   9  no typeface found for the text draw
 *  10  the center-pixel readback verification failed (window A)
 *  11  the swap failed or left a GL error (window A)
 *  12  SDL_CreateWindow (hot-switch window C) or its size query failed
 *  13  window C's software surface frame failed
 *  14  SDL_GL_CreateContext on window C failed
 *  15  GrDirectContexts::MakeGL() failed (window C)
 *  16  the wrap / draw / readback verification failed (window C)
 *  17  SDL_CreateWindow (control window B) or its size query failed
 *  18  window B's software surface frame failed
 *
 * Window B's SDL_GL_CreateContext deliberately has no exit code: its
 * rejection IS the flag-gate finding (test 3). Were it accepted, window B
 * would run the same 15/16 chain.
 *
 * Failure paths exit without unwinding the Skia/SDL objects (a probe that
 * dies mid-chain is exactly when you want the state to still be inspectable);
 * the success path tears everything down in reverse creation order so a
 * sanitizer build stays clean.
 */

#include <SDL3/SDL.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// Skia (libskia2 prebuilt). The include root is the skia2::skia2 interface
// include dir, so these resolve as "include/...".
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/GrTypes.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLAssembleInterface.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

namespace {

enum Exit : int {
  kOk = 0,
  kBadArg = 1,
  kSdlInit = 2,
  kWindowCreate = 3,
  kGlContext = 4,
  kGlStrings = 5,
  kGlInterface = 6,
  kGaneshContext = 7,
  kWrapTarget = 8,
  kTypeface = 9,
  kReadback = 10,
  kSwap = 11,
  kHotWindowCreate = 12,    // window C: the flagged hot-switch window
  kHotSwSurface = 13,       // window C's software frame (before any GL context)
  kHotGlContext = 14,       // SDL_GL_CreateContext on window C
  kHotGanesh = 15,          // MakeGL on window C (or on the control window B)
  kHotVerify = 16,          // wrap / draw / readback / swap on C (or B)
  kControlWindowCreate = 17,  // window B: the flagless control
  kControlSwSurface = 18,     // window B's software frame
};

[[noreturn]] void fail(int code, const char* step, const std::string& detail) {
  fprintf(stderr, "[probe_gl] FAIL  exit=%d  step=%s\n", code, step);
  fprintf(stderr, "[probe_gl]        %s\n", detail.c_str());
  exit(code);
}

std::string sdl_error() {
  const char* e = SDL_GetError();
  return (e != nullptr && e[0] != '\0') ? std::string(e) : std::string("(no SDL_GetError message)");
}

std::string to_lower(std::string s) {
  for (char& c : s) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return s;
}

std::string gl_string(GLenum name) {
  const GLubyte* s = glGetString(name);
  return (s != nullptr) ? std::string(reinterpret_cast<const char*>(s)) : std::string();
}

std::string gl_error_str(GLenum e) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "0x%04X", static_cast<unsigned>(e));
  return buf;
}

// Drains every pending GL error and returns the first one (GL_NO_ERROR when
// the queue was empty).
GLenum drain_gl_errors() {
  GLenum first = GL_NO_ERROR;
  for (;;) {
    const GLenum e = glGetError();
    if (e == GL_NO_ERROR) {
      return first;
    }
    if (first == GL_NO_ERROR) {
      first = e;
    }
  }
}

size_t count_words(const std::string& s) {
  size_t count = 0;
  bool inWord = false;
  for (const char c : s) {
    const bool isSpace = (c == ' ' || c == '\n' || c == '\t');
    if (!isSpace && !inWord) {
      ++count;
    }
    inWord = !isSpace;
  }
  return count;
}

struct GlContextInfo {
  SDL_GLContext handle = nullptr;
  std::string flavor;  // "GLES3" or "desktop GL"
  std::string version;
  std::string vendor;
  std::string renderer;
  std::string extensions;
  bool es = false;
};

// Tries GLES3 (ES profile, 3.0) first and falls back to desktop GL. An ES
// context that comes back reporting a non-ES version is treated as a miss and
// retried, because some drivers silently downgrade an ES request.
GlContextInfo create_gl_context(SDL_Window* window) {
  struct Attempt {
    const char* label;
    int profileMask;
    int major;
    int minor;
  };
  const Attempt attempts[] = {
      {"GLES3 (ES profile, 3.0)", SDL_GL_CONTEXT_PROFILE_ES, 3, 0},
      {"desktop GL (no profile constraint)", 0, 0, 0},
  };

  std::string lastError = "no attempt ran";
  for (const Attempt& attempt : attempts) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, attempt.profileMask);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, attempt.major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, attempt.minor);

    printf("[probe_gl] context attempt: %s\n", attempt.label);
    const SDL_GLContext ctx = SDL_GL_CreateContext(window);
    if (ctx == nullptr) {
      lastError = sdl_error();
      printf("[probe_gl]   SDL_GL_CreateContext failed: %s\n", lastError.c_str());
      continue;
    }
    SDL_GL_MakeCurrent(window, ctx);
    drain_gl_errors();

    GlContextInfo info;
    info.handle = ctx;
    info.version = gl_string(GL_VERSION);
    info.vendor = gl_string(GL_VENDOR);
    info.renderer = gl_string(GL_RENDERER);
    info.extensions = gl_string(GL_EXTENSIONS);

    if (info.version.empty()) {
      lastError = "SDL_GL_CreateContext succeeded but GL_VERSION is empty";
      printf("[probe_gl]   created, but GL_VERSION is empty; retrying\n");
      SDL_GL_DestroyContext(ctx);
      continue;
    }
    info.es = info.version.rfind("OpenGL ES", 0) == 0;
    if (attempt.profileMask == SDL_GL_CONTEXT_PROFILE_ES && !info.es) {
      lastError = "ES profile requested but GL_VERSION is not ES: " + info.version;
      printf("[probe_gl]   created, but not ES (%s); retrying as desktop GL\n",
             info.version.c_str());
      SDL_GL_DestroyContext(ctx);
      continue;
    }
    info.flavor = info.es ? "GLES3" : "desktop GL";
    printf("[probe_gl]   OK: %s context\n", info.flavor.c_str());
    return info;
  }
  fail(kGlContext, "SDL_GL_CreateContext", lastError);
}

// The shared draw: dark background, one centered rect (the pixel-verification
// target - centered so a surface-origin flip cannot move it off the sample
// point), and two lines of text.
void draw_probe_frame(SkSurface* surface, GrDirectContext* grCtx, const sk_sp<SkTypeface>& typeface,
                      const char* label, SkColor rectColor, int width, int height,
                      const char* rendererText) {
  SkCanvas* canvas = surface->getCanvas();
  canvas->clear(SkColorSetRGB(0x18, 0x18, 0x22));

  const float rectW = 240.0f;
  const float rectH = 140.0f;
  const float rectX = (static_cast<float>(width) - rectW) * 0.5f;
  const float rectY = (static_cast<float>(height) - rectH) * 0.5f;
  SkPaint rectPaint;
  rectPaint.setColor(rectColor);
  canvas->drawRect(SkRect::MakeXYWH(rectX, rectY, rectW, rectH), rectPaint);

  SkFont font(typeface, 22.0f);
  SkPaint textPaint;
  textPaint.setColor(SK_ColorWHITE);
  canvas->drawString(label, 24.0f, 40.0f, font, textPaint);
  canvas->drawString(rendererText, 24.0f, 72.0f, font, textPaint);

  grCtx->flushAndSubmit();
}

// Binds FBO 0 explicitly (Skia may leave any target bound) and reads the
// center pixel. Returns false on a GL error.
bool read_center_pixel(int width, int height, unsigned char out[4], GLenum* glErr) {
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
  *glErr = drain_gl_errors();
  return *glErr == GL_NO_ERROR;
}

void print_pixel(const char* what, const unsigned char px[4]) {
  printf("[probe_gl] %s: rgba(%u,%u,%u,%u)\n", what, static_cast<unsigned>(px[0]),
         static_cast<unsigned>(px[1]), static_cast<unsigned>(px[2]),
         static_cast<unsigned>(px[3]));
}

// True for the probe's red rect, tolerant of a BGRA-interpreted default
// framebuffer (only R and B swap).
bool pixel_is_red(const unsigned char px[4]) {
  return (px[0] > 150 && px[1] < 120 && px[2] < 120) ||
         (px[2] > 150 && px[0] < 120 && px[1] < 120);
}

// Assembles the GrGLInterface for the CURRENT GL context. The native
// interface comes first; libskia2 v0.1.1 (linux-x64) ships the "none"
// native-interface stub (always null - its GN args select no X11/EGL GL
// loader), so in practice the SDL-resolved assembled interface is what runs.
// es picks the GLES vs. desktop variant - the interface must match the
// context it draws through, and on the offscreen driver a second window's
// context can come up as a different flavor than window A's.
//
// The egl* name filter in the resolver is load-bearing, not decoration. The
// assembler probes "eglQueryString" / "eglGetCurrentDisplay" through it
// (GrGetEGLQueryAndDisplay), and SDL's X11 loader - Mesa's
// libGLdispatch.so.0 - resolves BOTH to non-null GLX-side dispatch stubs
// even when the context is GLX-only. eglGetCurrentDisplay() through those
// stubs returns 0xffffffffffffff18, and eglQueryString(that garbage,
// EGL_EXTENSIONS) returns the same garbage non-null pointer, which
// GrGLExtensions::init then dereferences -> SIGSEGV during interface
// assembly. Returning null for egl* names makes the assembler skip the EGL
// extension query; the GL extension list still comes from
// glGetString(GL_EXTENSIONS), which is the right source here anyway.
sk_sp<const GrGLInterface> assemble_gl_interface(SDL_Window* window, bool es) {
  sk_sp<const GrGLInterface> glInterface = GrGLMakeNativeInterface();
  const char* source = "GrGLMakeNativeInterface()";
  if (!glInterface) {
    const auto resolve = +[](void* /*ctx*/, const char name[]) -> GrGLFuncPtr {
      // SDL 3.4's SDL_GL_GetProcAddress resolves against the current context.
      if (name != nullptr && name[0] == 'e' && name[1] == 'g' && name[2] == 'l') {
        return nullptr;
      }
      const SDL_FunctionPointer proc = SDL_GL_GetProcAddress(name);
      return reinterpret_cast<GrGLFuncPtr>(proc);
    };
    glInterface = es ? GrGLMakeAssembledGLESInterface(window, resolve)
                     : GrGLMakeAssembledGLInterface(window, resolve);
    source = es ? "GrGLMakeAssembledGLESInterface() via SDL_GL_GetProcAddress"
                : "GrGLMakeAssembledGLInterface() via SDL_GL_GetProcAddress";
  }
  printf("[probe_gl] GrGLInterface: %s\n", source);
  return glInterface;
}

struct GlFrameHandles {
  SDL_GLContext ctx = nullptr;
  sk_sp<GrDirectContext> grCtx;
  sk_sp<SkSurface> surface;
};

// The GL half of a hot-switched window: a Ganesh context over the window's
// already-current GL context, an FBO-0 wrap, one green frame, readback
// verification and swap. The exit codes are shared by the flagged hot-switch
// window and the flagless control window (when its CreateContext is accepted).
GlFrameHandles gl_frame(SDL_Window* window, SDL_GLContext ctx, int width, int height,
                        const sk_sp<SkTypeface>& typeface, const char* label,
                        const char* rendererText, int ganeshCode, int verifyCode) {
  GlFrameHandles h;
  h.ctx = ctx;
  // A fresh interface for THIS window's context flavor (the caller has made
  // this context current): on the offscreen driver a second window's context
  // comes up as desktop 4.1 compat even when ES 3.0 was requested, and an
  // interface must match the context it draws through.
  const std::string version = gl_string(GL_VERSION);
  const bool es = version.rfind("OpenGL ES", 0) == 0;
  const sk_sp<const GrGLInterface> iface = assemble_gl_interface(window, es);
  if (!iface) {
    fail(ganeshCode, "GL interface assembly (hot-switch window)",
         "GrGLMakeNativeInterface() and the SDL-resolved assembled interface "
         "both returned null");
  }
  h.grCtx = GrDirectContexts::MakeGL(iface);
  if (!h.grCtx) {
    fail(ganeshCode, "GrDirectContexts::MakeGL (hot-switch window)", "returned null");
  }
  GLint samples = 0;
  GLint stencilBits = 0;
  glGetIntegerv(GL_SAMPLES, &samples);
  glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
  GrGLFramebufferInfo fbInfo;
  fbInfo.fFBOID = 0;
  fbInfo.fFormat = static_cast<GrGLenum>(GL_RGBA8);
  const GrBackendRenderTarget target =
      GrBackendRenderTargets::MakeGL(width, height, samples, stencilBits, fbInfo);
  h.surface = SkSurfaces::WrapBackendRenderTarget(
      h.grCtx.get(), target, kBottomLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType, nullptr,
      nullptr);
  if (!h.surface) {
    fail(verifyCode, "SkSurfaces::WrapBackendRenderTarget (hot-switch window)", "returned null");
  }
  draw_probe_frame(h.surface.get(), h.grCtx.get(), typeface, label,
                   SkColorSetRGB(0x40, 0xC0, 0x60), width, height, rendererText);

  unsigned char pixel[4] = {0, 0, 0, 0};
  GLenum glErr = GL_NO_ERROR;
  if (!read_center_pixel(width, height, pixel, &glErr)) {
    fail(verifyCode, "glReadPixels (hot-switch window)", gl_error_str(glErr));
  }
  print_pixel("readback @ center (hot-switch window)", pixel);
  // Green survives a BGRA interpretation (only R and B swap).
  if (!(pixel[1] > 120 && pixel[0] < 120 && pixel[2] < 120)) {
    fail(verifyCode, "center pixel check (hot-switch window)", "expected the green rect");
  }
  if (!SDL_GL_SwapWindow(window)) {
    fail(verifyCode, "SDL_GL_SwapWindow (hot-switch window)", sdl_error());
  }
  glErr = drain_gl_errors();
  if (glErr != GL_NO_ERROR) {
    fail(verifyCode, "glGetError after swap (hot-switch window)", gl_error_str(glErr));
  }
  return h;
}

// Reverse of creation order, with the Ganesh context released while its GL
// context is still current (its destructor releases GL resources).
void teardown_gl_frame(SDL_Window* window, GlFrameHandles& h) {
  h.surface.reset();
  SDL_GL_MakeCurrent(window, h.ctx);
  h.grCtx.reset();
  SDL_GL_DestroyContext(h.ctx);
}

int run() {
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fail(kSdlInit, "SDL_Init(SDL_INIT_VIDEO)", sdl_error());
  }
  // SDL 3.4's SDL_GetVersion() returns the packed SDL_VERSIONNUM int (the
  // SDL_version struct is gone): major*1000000 + minor*1000 + patch.
  const int sdlVersion = SDL_GetVersion();
  const char* videoDriver = SDL_GetCurrentVideoDriver();
  printf("[probe_gl] SDL %d.%d.%d (linked), video driver: %s\n", sdlVersion / 1000000,
         (sdlVersion / 1000) % 1000, sdlVersion % 1000,
         (videoDriver != nullptr) ? videoDriver : "?");

  // --- Window A: the GL window ------------------------------------------------
  SDL_Window* windowA = SDL_CreateWindow("drawgui probe_gl (GL)", 640, 480, SDL_WINDOW_OPENGL);
  if (windowA == nullptr) {
    fail(kWindowCreate, "SDL_CreateWindow (SDL_WINDOW_OPENGL)", sdl_error());
  }
  int winW = 0;
  int winH = 0;
  if (!SDL_GetWindowSizeInPixels(windowA, &winW, &winH) || winW <= 0 || winH <= 0) {
    fail(kWindowCreate, "SDL_GetWindowSizeInPixels (window A)", sdl_error());
  }
  printf("[probe_gl] window A: %dx%d pixels, SDL_WINDOW_OPENGL\n", winW, winH);

  // --- GL context + strings ----------------------------------------------------
  // Not const: the round-trip check may swap in a recreated context handle.
  GlContextInfo gl = create_gl_context(windowA);
  if (gl.vendor.empty() || gl.renderer.empty()) {
    fail(kGlStrings, "glGetString(GL_VENDOR/GL_RENDERER)", "empty after context creation");
  }
  printf("[probe_gl] GL_VENDOR   = %s\n", gl.vendor.c_str());
  printf("[probe_gl] GL_RENDERER = %s\n", gl.renderer.c_str());
  printf("[probe_gl] GL_VERSION  = %s\n", gl.version.c_str());
  printf("[probe_gl] GL_EXTENSIONS: %zu entries\n", count_words(gl.extensions));
  const std::string rendererLower = to_lower(gl.renderer);
  const bool softwareRenderer = rendererLower.find("llvmpipe") != std::string::npos ||
                                rendererLower.find("softpipe") != std::string::npos ||
                                rendererLower.find("swrast") != std::string::npos;
  printf("[probe_gl] software renderer (llvmpipe/softpipe/swrast): %s\n",
         softwareRenderer ? "YES" : "no");

  // --- Skia Ganesh -------------------------------------------------------------
  // The interface is assembled for the current context's flavor by
  // assemble_gl_interface() (the native interface when the prebuilt Skia
  // carries a platform loader; libskia2 v0.1.1 linux-x64 ships the "none"
  // stub, so the SDL-resolved path is what runs here).
  sk_sp<const GrGLInterface> glInterface = assemble_gl_interface(windowA, gl.es);
  if (!glInterface) {
    fail(kGlInterface, "GL interface assembly",
         "GrGLMakeNativeInterface() and the SDL-resolved assembled interface both "
         "returned null");
  }

  sk_sp<GrDirectContext> grCtx = GrDirectContexts::MakeGL(glInterface);
  if (!grCtx) {
    fail(kGaneshContext, "GrDirectContexts::MakeGL", "returned null (window A)");
  }
  printf("[probe_gl] Ganesh GL context (GrDirectContexts::MakeGL): OK\n");

  // --- Typeface ----------------------------------------------------------------
  const sk_sp<SkFontMgr> fontMgr = SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType());
  sk_sp<SkTypeface> typeface;
  std::string matchedFamily;
  const char* families[] = {"sans-serif", "Noto Sans", "DejaVu Sans", "Liberation Sans"};
  for (const char* family : families) {
    typeface = fontMgr->matchFamilyStyle(family, SkFontStyle::Normal());
    if (typeface) {
      matchedFamily = family;
      break;
    }
  }
  if (!typeface) {
    fail(kTypeface, "SkFontMgr::matchFamilyStyle", "no typeface for any candidate family");
  }
  printf("[probe_gl] typeface: family \"%s\"\n", matchedFamily.c_str());

  // --- Wrap FBO 0 ----------------------------------------------------------------
  GLint samples = 0;
  GLint stencilBits = 0;
  glGetIntegerv(GL_SAMPLES, &samples);
  glGetIntegerv(GL_STENCIL_BITS, &stencilBits);

  GrGLFramebufferInfo fbInfo;
  fbInfo.fFBOID = 0;
  // FBO 0's internal format is not queryable on desktop GL; GL_RGBA8 is the
  // assumption, and the readback check below tolerates a BGRA interpretation.
  fbInfo.fFormat = static_cast<GrGLenum>(GL_RGBA8);

  const GrBackendRenderTarget target =
      GrBackendRenderTargets::MakeGL(winW, winH, samples, stencilBits, fbInfo);
  if (!target.isValid()) {
    fail(kWrapTarget, "GrBackendRenderTargets::MakeGL", "invalid render target (window A)");
  }
  sk_sp<SkSurface> surface = SkSurfaces::WrapBackendRenderTarget(
      grCtx.get(), target, kBottomLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType, nullptr, nullptr);
  if (!surface) {
    fail(kWrapTarget, "SkSurfaces::WrapBackendRenderTarget",
         "returned null (fbo 0, window A)");
  }
  printf("[probe_gl] WrapBackendRenderTarget(fbo 0, %dx%d, %d samples, %d stencil): OK\n", winW,
         winH, samples, stencilBits);

  // --- Draw, verify, swap ---------------------------------------------------------
  draw_probe_frame(surface.get(), grCtx.get(), typeface, "probe_gl: rect + text",
                   SkColorSetRGB(0xE0, 0x40, 0x40), winW, winH, gl.renderer.c_str());

  unsigned char pixel[4] = {0, 0, 0, 0};
  GLenum glErr = GL_NO_ERROR;
  if (!read_center_pixel(winW, winH, pixel, &glErr)) {
    fail(kReadback, "glReadPixels (window A)", gl_error_str(glErr));
  }
  print_pixel("readback @ center (pre-swap)", pixel);
  // Red rect, tolerant of a BGRA-interpreted default framebuffer.
  if (!pixel_is_red(pixel)) {
    fail(kReadback, "center pixel check (window A)",
         "expected the red rect (or its BGRA swap), got something else");
  }
  printf("[probe_gl] center pixel: red rect verified\n");

  if (!SDL_GL_SwapWindow(windowA)) {
    fail(kSwap, "SDL_GL_SwapWindow (window A)", sdl_error());
  }
  glErr = drain_gl_errors();
  if (glErr != GL_NO_ERROR) {
    fail(kSwap, "glGetError after swap (window A)", gl_error_str(glErr));
  }
  printf("[probe_gl] swap: OK\n");

  unsigned char postSwap[4] = {0, 0, 0, 0};
  if (read_center_pixel(winW, winH, postSwap, &glErr)) {
    print_pixel("post-swap readback (informational)", postSwap);
  } else {
    printf("[probe_gl] post-swap readback errored (informational): %s\n",
           gl_error_str(glErr).c_str());
  }

  // --- Hot-switch test 1: GL window -> software surface (GL -> SW) -----------------
  // Window A keeps its GL context and GL frame; the windowing layer is asked
  // for a software surface anyway. A rejection here is a finding, not a
  // failure: it is recorded and tests 2 and 3 still run.
  printf("[probe_gl] --- hot-switch test 1: GL window -> software surface (window A) ---\n");
  // Canary object for the round-trip check: bound and uploaded, because a
  // generated-but-never-uploaded buffer answers glIsBuffer == 0 on this Mesa
  // D3D12 backend (a detection quirk, not a namespace reset).
  GLuint canary = 0;
  glGenBuffers(1, &canary);
  glBindBuffer(GL_ARRAY_BUFFER, canary);
  glBufferData(GL_ARRAY_BUFFER, 4, nullptr, GL_STATIC_DRAW);
  bool glToSwOk = false;
  std::string glToSwErr;
  {
    SDL_Surface* swA = SDL_GetWindowSurface(windowA);
    if (swA == nullptr) {
      glToSwErr = sdl_error();
      printf("[probe_gl] SDL_GetWindowSurface (GL window): REJECTED: %s\n",
             glToSwErr.c_str());
    } else if (!SDL_LockSurface(swA)) {
      glToSwErr = sdl_error();
      printf("[probe_gl] SDL_LockSurface (GL window): REJECTED: %s\n", glToSwErr.c_str());
    } else {
      std::memset(swA->pixels, 0x40,
                  static_cast<size_t>(swA->pitch) * static_cast<size_t>(swA->h));
      SDL_UnlockSurface(swA);
      if (!SDL_UpdateWindowSurface(windowA)) {
        glToSwErr = sdl_error();
        printf("[probe_gl] SDL_UpdateWindowSurface (GL window): REJECTED: %s\n",
               glToSwErr.c_str());
      } else {
        glToSwOk = true;
        printf("[probe_gl] window A software surface: %dx%d pitch %d, presented OK over the "
               "GL frame\n",
               swA->w, swA->h, swA->pitch);
      }
    }
  }

  // Round trip: does window A's GL pipeline still work after the software
  // present? (Informational - a finding, not a chain link.)
  //
  // The offscreen driver is flagged SLOW_FRAMEBUFFER, so its window surface
  // goes through SDL's texture-framebuffer path: SDL_CreateWindowTexture
  // attaches a 2D renderer to the window and the present renders through it,
  // leaving the renderer's OWN GL context current when it returns. On the
  // WSLg D3D12 EGL stack window A's context cannot even be made current
  // again after that (eglMakeCurrent rejects it with EGL_BAD_CONTEXT, and it
  // stays rejected even after the renderer is destroyed), while drawing
  // through the stale objects of whatever context is current either no-ops
  // (INVALID_ENUM) or crashes inside the D3D12 backend - which is exactly
  // what Skia's mesh draws did before this check existed.
  //
  // So: if the current context is no longer window A's, restore it with
  // SDL_GL_MakeCurrent and, when that is rejected, recreate the context. A
  // bound canary buffer then verifies the object namespace, and on a genuine
  // namespace reset (or a recreated context) the Ganesh context and the FBO-0
  // wrap are rebuilt before the round-trip draw.
  bool glRoundTripOk = false;
  bool objectsSurvived = true;
  bool contextRecreated = false;
  bool ganeshRebuilt = false;
  if (glToSwOk) {
    bool glContextUsable = false;
    if (SDL_GL_GetCurrentContext() != gl.handle) {
      printf("[probe_gl] GL context after the software present: NOT window A's - the SDL\n"
             "[probe_gl]   texture-framebuffer renderer's context is current (the offscreen\n"
             "[probe_gl]   driver's SLOW_FRAMEBUFFER path); attempting to restore...\n");
      if (SDL_GL_MakeCurrent(windowA, gl.handle)) {
        printf("[probe_gl]   window A's context: restored via SDL_GL_MakeCurrent\n");
        glContextUsable = true;
      } else {
        const std::string makeErr = sdl_error();
        printf("[probe_gl]   SDL_GL_MakeCurrent(window A): REJECTED: %s\n"
               "[probe_gl]   recreating the context on window A...\n",
               makeErr.c_str());
        const SDL_GLContext fresh = SDL_GL_CreateContext(windowA);
        if (fresh != nullptr && SDL_GL_MakeCurrent(windowA, fresh)) {
          SDL_GL_DestroyContext(gl.handle);
          gl.handle = fresh;
          contextRecreated = true;
          glContextUsable = true;
          printf("[probe_gl]   fresh context on window A: OK (%s)\n",
                 gl_string(GL_VERSION).c_str());
        } else {
          if (fresh != nullptr) {
            SDL_GL_DestroyContext(fresh);
          }
          printf("[probe_gl]   recreation FAILED: %s\n", sdl_error().c_str());
        }
      }
    } else {
      printf("[probe_gl] GL context after the software present: window A's own, unchanged\n");
      glContextUsable = true;
    }

    if (glContextUsable) {
      objectsSurvived = glIsBuffer(canary) != 0;
      if (!objectsSurvived || contextRecreated) {
        surface.reset();
        grCtx.reset();
        // Re-assemble for the CURRENT context's flavor (same rule as
        // gl_frame(): the interface must match the context it draws through -
        // a recreated context can come up as a different flavor).
        const std::string nowVersion = gl_string(GL_VERSION);
        const bool nowEs = nowVersion.rfind("OpenGL ES", 0) == 0;
        const sk_sp<const GrGLInterface> rebuiltIface =
            assemble_gl_interface(windowA, nowEs);
        grCtx = rebuiltIface ? GrDirectContexts::MakeGL(rebuiltIface) : nullptr;
        if (!grCtx) {
          printf("[probe_gl]   rebuild: MakeGL null (GL_VERSION=%s, err=0x%04X)\n",
                 nowVersion.c_str(), static_cast<unsigned>(glGetError()));
        }
        if (grCtx) {
          surface = SkSurfaces::WrapBackendRenderTarget(
              grCtx.get(), target, kBottomLeft_GrSurfaceOrigin, kRGBA_8888_SkColorType,
              nullptr, nullptr);
        }
        ganeshRebuilt = (grCtx != nullptr && surface != nullptr);
        drain_gl_errors();
      }
    }
    if (ganeshRebuilt || (!contextRecreated && objectsSurvived)) {
      draw_probe_frame(surface.get(), grCtx.get(), typeface, "probe_gl: back to GL",
                       SkColorSetRGB(0xE0, 0x40, 0x40), winW, winH, gl.renderer.c_str());
      unsigned char rt[4] = {0, 0, 0, 0};
      GLenum rtErr = GL_NO_ERROR;
      const bool rtRead = read_center_pixel(winW, winH, rt, &rtErr);
      print_pixel("round-trip readback @ center", rt);
      glRoundTripOk = rtRead && pixel_is_red(rt);
      if (glRoundTripOk && !SDL_GL_SwapWindow(windowA)) {
        glRoundTripOk = false;
      }
      if (glRoundTripOk && drain_gl_errors() != GL_NO_ERROR) {
        glRoundTripOk = false;
      }
    }
    printf("[probe_gl] GL round trip on window A after the software present: %s\n",
           glRoundTripOk ? "OK (red rect verified again)" : "FAILED");
    if (contextRecreated) {
      printf("[probe_gl]   GL context: RECREATED on window A after the hijack; Ganesh "
             "context %s\n",
             ganeshRebuilt ? "rebuilt over the fresh context" : "rebuild FAILED");
    } else if (objectsSurvived) {
      printf("[probe_gl]   GL object namespace: survived the software present\n");
    } else {
      printf("[probe_gl]   GL object namespace: RESET by the software present; Ganesh "
             "context %s\n",
             ganeshRebuilt ? "rebuilt with fresh GL objects" : "rebuild FAILED");
    }
  }

  // --- Hot-switch test 2: software surface -> GL on a flagged window (SW -> GL) ----
  // Window C is created WITH SDL_WINDOW_OPENGL but has no context yet: the
  // software presenter first, then GL on the same window. This is the
  // configuration expected to work, so every step of the chain has its own
  // exit code.
  printf("[probe_gl] --- hot-switch test 2: software surface -> GL on a flagged window "
         "(window C) ---\n");
  SDL_Window* windowC =
      SDL_CreateWindow("drawgui probe_gl (hot-switch, flagged)", 320, 240, SDL_WINDOW_OPENGL);
  if (windowC == nullptr) {
    fail(kHotWindowCreate, "SDL_CreateWindow (SDL_WINDOW_OPENGL, no context yet)", sdl_error());
  }
  int cW = 0;
  int cH = 0;
  if (!SDL_GetWindowSizeInPixels(windowC, &cW, &cH) || cW <= 0 || cH <= 0) {
    fail(kHotWindowCreate, "SDL_GetWindowSizeInPixels (window C)", sdl_error());
  }

  SDL_Surface* swC = SDL_GetWindowSurface(windowC);
  if (swC == nullptr) {
    fail(kHotSwSurface, "SDL_GetWindowSurface (flagged window, no GL context)", sdl_error());
  }
  if (!SDL_LockSurface(swC)) {
    fail(kHotSwSurface, "SDL_LockSurface (window C)", sdl_error());
  }
  std::memset(swC->pixels, 0x80, static_cast<size_t>(swC->pitch) * static_cast<size_t>(swC->h));
  SDL_UnlockSurface(swC);
  if (!SDL_UpdateWindowSurface(windowC)) {
    fail(kHotSwSurface, "SDL_UpdateWindowSurface (window C)", sdl_error());
  }
  printf("[probe_gl] window C software surface: %dx%d pitch %d, presented OK (no GL context "
         "yet)\n",
         swC->w, swC->h, swC->pitch);

  // Now attach GL to the same window and draw over it.
  const SDL_GLContext ctxC = SDL_GL_CreateContext(windowC);
  if (ctxC == nullptr) {
    fail(kHotGlContext, "SDL_GL_CreateContext (flagged window after software present)",
         sdl_error());
  }
  if (!SDL_GL_MakeCurrent(windowC, ctxC)) {
    fail(kHotGlContext, "SDL_GL_MakeCurrent (window C)", sdl_error());
  }
  drain_gl_errors();
  printf("[probe_gl] SDL_GL_CreateContext on window C after its software frame: OK (%s)\n",
         gl_string(GL_VERSION).c_str());

  GlFrameHandles cFrame = gl_frame(windowC, ctxC, cW, cH, typeface,
                                   "hot-switch: SW surface -> GL", gl.renderer.c_str(),
                                   kHotGanesh, kHotVerify);
  printf("[probe_gl] window C: GL draw + readback + swap OK after the software frame\n");

  // Informational: does window C's software surface still present after its
  // GL frame? (Last presenter to draw wins.)
  const bool cSwAfterGl = SDL_UpdateWindowSurface(windowC);
  printf("[probe_gl] informational: re-presenting C's software surface after its GL frame: %s\n",
         cSwAfterGl ? "ok" : sdl_error().c_str());

  // --- Hot-switch test 3 (control): flagless window, software -> GL ----------------
  // Window B has no SDL_WINDOW_OPENGL flag. Its software frame must work;
  // its SDL_GL_CreateContext attempt is the measurement - on current SDL the
  // call checks the flag itself and rejects the window, which is the finding.
  printf("[probe_gl] --- hot-switch test 3 (control): flagless window, software -> GL "
         "attempt ---\n");
  SDL_Window* windowB = SDL_CreateWindow("drawgui probe_gl (control, no flag)", 320, 240, 0);
  if (windowB == nullptr) {
    fail(kControlWindowCreate, "SDL_CreateWindow (no SDL_WINDOW_OPENGL flag)", sdl_error());
  }
  int bW = 0;
  int bH = 0;
  if (!SDL_GetWindowSizeInPixels(windowB, &bW, &bH) || bW <= 0 || bH <= 0) {
    fail(kControlWindowCreate, "SDL_GetWindowSizeInPixels (window B)", sdl_error());
  }

  SDL_Surface* swB = SDL_GetWindowSurface(windowB);
  if (swB == nullptr) {
    fail(kControlSwSurface, "SDL_GetWindowSurface (plain window)", sdl_error());
  }
  if (!SDL_LockSurface(swB)) {
    fail(kControlSwSurface, "SDL_LockSurface (window B)", sdl_error());
  }
  std::memset(swB->pixels, 0xC0, static_cast<size_t>(swB->pitch) * static_cast<size_t>(swB->h));
  SDL_UnlockSurface(swB);
  if (!SDL_UpdateWindowSurface(windowB)) {
    fail(kControlSwSurface, "SDL_UpdateWindowSurface (plain window)", sdl_error());
  }
  printf("[probe_gl] window B (no flag) software surface: %dx%d pitch %d, presented OK\n",
         swB->w, swB->h, swB->pitch);

  bool bGlAccepted = false;
  std::string bGlErr;
  GlFrameHandles bFrame;
  SDL_GLContext ctxB = SDL_GL_CreateContext(windowB);
  if (ctxB != nullptr && !SDL_GL_MakeCurrent(windowB, ctxB)) {
    // Accepted but not even makeable-current: same practical outcome.
    bGlErr = sdl_error();
    SDL_GL_DestroyContext(ctxB);
    ctxB = nullptr;
  }
  if (ctxB == nullptr) {
    if (bGlErr.empty()) {
      bGlErr = sdl_error();
    }
    printf("[probe_gl] SDL_GL_CreateContext on the flagless window: REJECTED: %s\n",
           bGlErr.c_str());
  } else {
    drain_gl_errors();
    bFrame = gl_frame(windowB, ctxB, bW, bH, typeface, "control: GL on flagless window",
                      gl.renderer.c_str(), kHotGanesh, kHotVerify);
    bGlAccepted = true;
    printf("[probe_gl] window B (flagless): GL frame OK - no flag gate on this SDL\n");
    const bool bSwAfterGl = SDL_UpdateWindowSurface(windowB);
    printf("[probe_gl] informational: re-presenting B's software surface after its GL frame: "
           "%s\n",
           bSwAfterGl ? "ok" : sdl_error().c_str());
  }

  // --- Verdict + teardown -----------------------------------------------------------
  printf("[probe_gl] ---------------------------------------------------------------\n");
  printf("[probe_gl] RESULT: PASS (exit 0)\n");
  printf("[probe_gl] hot-switch findings:\n");
  const std::string glToSwFinding =
      glToSwOk
          ? std::string("FEASIBLE - a software surface presented over a live GL frame, no "
                        "teardown needed")
          : "REJECTED: " + glToSwErr;
  printf("[probe_gl]   GL->SW on a GL window (A): %s\n", glToSwFinding.c_str());
  printf("[probe_gl]   GL round trip on A after that software present: %s\n",
         glRoundTripOk ? "OK" : "FAILED");
  if (contextRecreated) {
    printf("[probe_gl]   (this driver presented the software surface through an SDL\n"
           "   renderer: window A's GL context was hijacked, no longer\n"
           "   makeable-current, and had to be RECREATED - the round trip above\n"
           "   measured the fresh context)\n");
  }
  printf("[probe_gl]   SW->GL on a flagged window (C): FEASIBLE - a software frame first, "
         "then SDL_GL_CreateContext + a Ganesh frame on the same window, no recreation\n");
  if (bGlAccepted) {
    printf("[probe_gl]   SW->GL on a flagless window (B): accepted - no flag gate on this\n"
           "SDL/build\n");
  } else {
    printf("[probe_gl]   SW->GL on a flagless window (B): REJECTED by SDL -\n"
           "SDL_GL_CreateContext checks the SDL_WINDOW_OPENGL flag itself, so a window\n"
           "created without the flag can never attach GL; it must be (re)created with\n"
           "SDL_WINDOW_OPENGL.  SDL said: %s\n",
           bGlErr.c_str());
  }
  printf("[probe_gl]   => create the window once with SDL_WINDOW_OPENGL; a software "
         "surface and a GL context can then share it, last presenter to draw wins\n");

  // Reverse of creation order, with each Skia context torn down while its GL
  // context is still current (its destructor releases GL resources).
  if (bGlAccepted) {
    teardown_gl_frame(windowB, bFrame);
  }
  SDL_DestroyWindow(windowB);

  teardown_gl_frame(windowC, cFrame);
  SDL_DestroyWindow(windowC);

  surface.reset();
  SDL_GL_MakeCurrent(windowA, gl.handle);
  grCtx.reset();
  glDeleteBuffers(1, &canary);
  SDL_GL_DestroyContext(gl.handle);
  SDL_DestroyWindow(windowA);
  SDL_Quit();
  return kOk;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0)) {
    printf("drawgui_probe_gl - standalone GPU presenter probe (no arguments).\n"
           "\n"
           "Exercises: SDL3 GL window (GLES3 first, desktop GL fallback), GL string\n"
           "queries + software-renderer flag, Skia Ganesh via GrDirectContexts::MakeGL\n"
           "(native interface, else an SDL-resolved assembled interface), FBO-0 wrap via\n"
           "SkSurfaces::WrapBackendRenderTarget, rect + text draw, pixel readback\n"
           "verification, swap, and the runtime presenter hot-switch (software surface\n"
           "<-> GL on one window: GL->SW on the GL window, SW->GL on a flagged window,\n"
           "flagless-window control).\n"
           "\n"
           "Environment: SDL_VIDEODRIVER as usual (x11 / offscreen / dummy).\n"
           "Exit codes: 0 pass; 2..18 one per failed step (see the file header).\n");
    return kOk;
  }
  if (argc > 1) {
    fprintf(stderr, "drawgui_probe_gl: unknown argument '%s' (try --help)\n", argv[1]);
    return kBadArg;
  }
  return run();
}