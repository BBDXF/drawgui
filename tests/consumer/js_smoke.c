/* Consumer of the installed drawgui::js component: registers a native module on
 * drawgui_js's QuickJS (exported C API) and runs an inline ES module. */
#include <drawgui/js/drawgui_js.h>

#include <stdio.h>
#include <string.h>

static JSValue twice(JSContext* ctx, JSValueConst self, int argc, JSValueConst* argv) {
  int32_t v = 0;
  (void)self;
  if (argc < 1 || JS_ToInt32(ctx, &v, argv[0]) < 0) return JS_EXCEPTION;
  return JS_NewInt32(ctx, v * 2);
}

static int init_fn(JSContext* ctx, JSModuleDef* m) {
  return JS_SetModuleExport(ctx, m, "twice", JS_NewCFunction(ctx, twice, "twice", 1));
}

static int register_mod(JSContext* ctx, void* user) {
  JSModuleDef* m = JS_NewCModule(ctx, "my", init_fn);
  (void)user;
  if (!m) return -1;
  return JS_AddModuleExport(ctx, m, "twice");
}

int main(void) {
  static const char src[] =
      "import { twice } from 'my';\n"
      "import * as dg from 'dg';\n"
      "if (twice(21) !== 42 || typeof dg.dg_abi_version !== 'function') { throw new Error('smoke failed'); };\n"
      "setTimeout(() => console.log('drawgui_js ok'), 1);\n";
  const char* av[] = {"js_smoke"};
  dgjs_t* js = dgjs_new(1, av);
  int code;
  if (!js || dgjs_register_modules(js, register_mod, NULL) != 0) return 2;
  if (dgjs_run_source(js, src, strlen(src), "smoke.mjs") != 0) return 2;
  code = dgjs_run(js);
  dgjs_free(js);
  return code;
}
