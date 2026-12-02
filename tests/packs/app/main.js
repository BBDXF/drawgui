// Run from a bundled executable (or --pack): resolves imports from the pack,
// loads icons by name and a theme from the pack.
import * as dg from "dg";
import * as host from "host";
import { check, answer } from "./lib/util.js";

check(answer === 42, "relative import from the pack");
const manifest = JSON.parse(dg.dg_res_read(null, "manifest.json").text);
check(manifest.name === "pack-test-app", "manifest readable");
check(dg.dg_res_read(null, "../manifest.json").status === -3, "'..' rejected");
check(dg.dg_res_read(null, "/etc/passwd").status === -3, "absolute path rejected");
check(dg.dg_res_read(null, "nope.txt").status === -13, "missing -> NOT_FOUND");

const app = dg.dg_app_create(null);
check(app, "app");
const add = dg.dg_app_load_icon(app, "add", "regular", 0);          // builtin pack
check(add > 0, "builtin icon " + add);
check(dg.dg_app_load_icon(app, "add", "filled", 0) > 0, "filled falls back to regular");
check(dg.dg_app_load_icon(app, "mine/dot", null, 0xff336699) > 0, "icon from the app's pack");
check(dg.dg_app_load_icon(app, "does-not-exist", null, 0) === -13, "missing icon");
check(dg.dg_theme_load_pack(app, "fluent2").value, "builtin theme fluent2");
check(dg.dg_theme_load_pack(app, "ant").value, "theme ant from the app's pack");
check(!dg.dg_theme_load_pack(app, "nope").value, "missing theme");
dg.dg_app_destroy(app);
print("pack app OK");
host.quit(0);
