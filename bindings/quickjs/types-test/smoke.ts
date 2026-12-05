import * as ui from "drawgui";

const app = ui.createApp();
const win = ui.createWindow(app, { title: "t", width: 400 });
const root = ui.wrap(win as never)!;
const b = ui.box(root, { width: 100, backgroundColor: "#fff", class: "x" });
const t = ui.table(b, {
  rowHeight: 30,
  columns: [{ title: "A", sortable: true }],
  onSelect: (e) => console.log(e.index),
});
t.on("select", (e) => e.index);
t.sort_by(0, true);
t.scroll_to(0);
const Badge = ui.register("badge", { props: [{ name: "n", type: "float" }], events: ["pop"] });
const bd = Badge(b, { n: 3 });
ui.emit(bd, "pop");
ui.setTokens(app, { a: 1 });
ui.on(null, "click", (e) => e.node);
ui.run(app);
// @ts-expect-error unknown prop type
ui.table(b, { rowHeight: "x" });
