/* Isolated context smoke test (dgjs_sandbox_*). */
#include <stdio.h>
#include <string.h>

#include "drawgui/js/drawgui_js.h"

static JSValue js_ping(JSContext* ctx, JSValueConst t, int argc, JSValueConst* argv) {
  (void)t; (void)argc; (void)argv;
  return JS_NewInt32(ctx, 7);
}
static int mod_init(JSContext* ctx, JSModuleDef* m) { return JS_SetModuleExport(ctx, m, "ping", JS_NewCFunction(ctx, js_ping, "ping", 0)); }
static int reg(JSContext* ctx, void* user) {
  (void)user;
  JSModuleDef* m = JS_NewCModule(ctx, "app", mod_init);
  return m && JS_AddModuleExport(ctx, m, "ping") == 0 ? 0 : -1;
}

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main(void) {
  char err[512];
  dgjs_sandbox_t* sb = dgjs_sandbox_new(16u << 20, 200.0);
  CHECK(sb);
  CHECK(dgjs_sandbox_register_modules(sb, reg, NULL) == 0);
  const char* ok = "import {ping} from 'app'; if (ping() !== 7) throw new Error('bad');";
  CHECK(dgjs_sandbox_eval(sb, ok, strlen(ok), "ok.js", err, sizeof err) == 0);
  /* no dg/host/timers/console by default */
  const char* deny = "import * as dg from 'dg';";
  CHECK(dgjs_sandbox_eval(sb, deny, strlen(deny), "deny.js", err, sizeof err) == 1);
  CHECK(strstr(err, "not available") != NULL);
  const char* glob = "if (typeof setTimeout !== 'undefined' || typeof console !== 'undefined' || typeof print !== 'undefined') throw new Error('leaked');";
  CHECK(dgjs_sandbox_eval(sb, glob, strlen(glob), "g.js", err, sizeof err) == 0);
  /* errors are contained, the context stays usable */
  const char* thr = "throw new Error('boom');";
  CHECK(dgjs_sandbox_eval(sb, thr, strlen(thr), "t.js", err, sizeof err) == 1);
  CHECK(strstr(err, "boom") != NULL);
  const char* rej = "await Promise.reject(new Error('late'));";
  CHECK(dgjs_sandbox_eval(sb, rej, strlen(rej), "r.js", err, sizeof err) == 1);
  CHECK(strstr(err, "late") != NULL);
  const char* loop = "for(;;){}";
  CHECK(dgjs_sandbox_eval(sb, loop, strlen(loop), "l.js", err, sizeof err) == 1);
  CHECK(dgjs_sandbox_eval(sb, ok, strlen(ok), "ok2.js", err, sizeof err) == 0);
  dgjs_sandbox_free(sb);
  printf("sandbox OK\n");
  return 0;
}
