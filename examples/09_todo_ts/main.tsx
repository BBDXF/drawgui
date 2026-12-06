// examples/09_todo_ts - a todo app in TypeScript + JSX (SolidJS-style: signals, no virtual DOM).
// Function-valued props are reactive, <For> keeps one set of nodes per todo, <Show> toggles a hint.
//
//   drawgui_qjs examples/09_todo_ts/main.tsx          (needs esbuild: npm i -g esbuild, or DRAWGUI_ESBUILD=...)
//   DG_VERIFY=1 drawgui_qjs examples/09_todo_ts/main.tsx
//   npx -p typescript tsc --noEmit -p examples/09_todo_ts   (types come from bindings/quickjs/*.d.ts)
import * as ui from "drawgui";
import { dg } from "drawgui";
import { signal, computed } from "drawgui/reactive";
import { render, Show, For } from "drawgui/jsx";

interface Todo { id: number; text: string; done: ReturnType<typeof signal<boolean>> }
let nextId = 1;
const mk = (text: string, done: boolean): Todo => ({ id: nextId++, text, done: signal(done) });
const todos = signal<Todo[]>([mk("Write the app", true), mk("Ship it", false)]);
const left = computed(() => todos().filter((t) => !t.done()).length);
let field!: ui.TextField, addBtn!: ui.Button;

function addTodo(): void {
  const text = String(field.get("text") ?? "").trim();
  if (!text) return;
  todos.update((l) => [...l, mk(text, false)]);
  field.set("text", "");
}

function App() {
  return (
    <box direction="column" width={420} height={420} gap={10} padding_l={16} padding_t={16}>
      <text width={380} height={24}>{() => `${left()} of ${todos().length} left`}</text>
      <box direction="row" gap={8} width={388} height={36}>
        <text_field width={260} height={36} ref={(n) => { field = n; }} />
        <button width={100} height={36} onActivate={addTodo} ref={(n) => { addBtn = n; }}>Add</button>
      </box>
      <Show when={() => todos().length === 0} fallback={null}>
        <text width={380} height={24}>Nothing to do!</text>
      </Show>
      <box direction="column" gap={4} width={388} height={260}>
        <For each={todos} key={(t) => t.id}>
          {(t) => (
            <checkbox width={340} height={28} text={t.text} checked={t.done}
              onToggle={(e) => t.done.set(!!e.value)} />
          )}
        </For>
      </box>
    </box>
  );
}

const app = ui.createApp();
ui.setTokens(app, { "color-primary": "#0f7b6c" });
const window = ui.createWindow(app, { title: "drawgui todo (TSX)", width: 420, height: 420 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX)!;
dg.dg_window_set_root(window, root);
render(() => <App />, root);
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

// --- self-check (DG_VERIFY=1) ---------------------------------------------------------------------------
if (ui.env("DG_VERIFY") === "1") {
  (async () => {
    const fail = (m: string) => { console.log("VERIFY FAIL: " + m); ui.quit(1); };
    setTimeout(() => fail("watchdog"), 20000);
    await ui.sleep(100);
    const click = (n: ui.Node) => {
      const r = dg.dg_node_get_rect(n.handle);
      const x = r.x + (r.w >> 1), y = r.y + (r.h >> 1);
      dg.dg_debug_warp_pointer(window, x, y);
      dg.dg_debug_post_pointer_button(window, 1, x, y);
      dg.dg_debug_post_pointer_button(window, 0, x, y);
    };
    field.set("text", "Verify me");
    click(addBtn);
    await ui.sleep(150);
    const l = todos();
    if (l.length !== 3 || l[2].text !== "Verify me") return fail(`add: ${JSON.stringify(l.map((t) => t.text))}`);
    if (left() !== 2) return fail(`left=${left()}`);
    l[0].done.set(false);
    if (left() !== 3) return fail("left after toggle");
    await ui.sleep(50);
    console.log("VERIFY OK");
    ui.quit(0);
  })();
}
