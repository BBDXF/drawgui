// Hand-written part of drawgui.d.ts (the generator tools/gen_dts.py appends the per-component
// types below). Mirrors bindings/quickjs/js/drawgui.js - keep in sync when its exports change.
import * as dg from "dg";
import type { dg_app_t, dg_window_t, dg_node_t, dg_model_t, dg_event } from "dg";

/** The host module (bindings/quickjs/src/host.cpp). */
export const host: {
  set_app(app: dg_app_t): void;
  set_event_handler(fn: (events: dg_event[]) => void): void;
  quit(code?: number): void;
  env(name: string): string | null;
  now(): number;
  read_file(path: string): string | ArrayBuffer | null;
  write_file(path: string, data: string | ArrayBuffer): boolean | number;
  argv: string[];
  [k: string]: unknown;
};
export { dg };
export type { dg_app_t, dg_window_t, dg_node_t, dg_event };

/** An event as delivered to handlers (the dg_event struct). */
export type UiEvent = dg_event;
export type EventHandler = (e: UiEvent) => void;
export type Unsubscribe = () => void;
/** A live node: a Node wrapper or a raw handle. */
export type NodeLike = Node | dg_node_t;
/** Parent argument of the ui.<kind> factories. */
export type Parent = NodeLike;
/** 0xAARRGGBB number or "#rgb" / "#rrggbb" / "#aarrggbb". */
export type Color = number | string;
/** Linear gradient: angle in degrees (0 = left to right, 90 = top to bottom), stops as [offset 0..1, color] (2..32, strictly increasing). */
export type Gradient = { angle?: number; stops: Array<[number, Color] | { offset: number; color: Color }> };
/** px number, "50%" or "auto". */
export type Length = number | string;

export const EVENT: Readonly<Record<string, number>>;
export const NODE: Readonly<Record<string, number>>;
export const ERR: Readonly<Record<string, number>>;
export const STYLE_LAYER: Readonly<Record<string, number>>;
export const BEHAVIOR: Readonly<Record<string, number>>;
export const KEY: Readonly<Record<string, number>>;
export const COMPONENT: Readonly<Record<string, number>>;

export class DrawguiError extends Error {
  constructor(what: string, status: number);
}
export function check(status: number | { status: number } | null | undefined, what?: string): number;

export interface AppOptions { fontDir?: string; fontFamily?: string; systemFont?: boolean }
export function createApp(opts?: AppOptions): dg_app_t;
export interface WindowOptions {
  title?: string; width?: number; height?: number; background?: number; resizable?: boolean;
  minWidth?: number; minHeight?: number; maxWidth?: number; maxHeight?: number; borderless?: boolean;
}
export function createWindow(app: dg_app_t, opts?: WindowOptions): dg_window_t;
export function loadStyle(app: dg_app_t, css: string, layer?: number): number;
/** Theme-format JSON (string or object) merged over the theme. */
export function setTokens(app: dg_app_t, json: string | object): number;
/** Stylesheet from a location: pack-relative path (mounted/embedded packs), else a file path. 0 ok, ERR.NOT_FOUND if absent. */
export function loadStyleFile(app: dg_app_t, location: string, layer?: number): number;
/** Theme-format JSON tokens from a location (same resolution as loadStyleFile). */
export function setTokensFile(app: dg_app_t, location: string): number;
/** Theme pair: <location>/theme.json (partial tokens) + optional <location>/user.css; replaces the previous pair live. */
export function applyThemePair(app: dg_app_t, location: string): number;
/** true when the location resolves (use for optional user files). */
export function resExists(app: dg_app_t | null, location: string): boolean;
export function color(v: Color): number;

export type StateName = "normal" | "hover" | "active" | "focus" | "checked" | "selected" | "disabled";
/** One render property by name; the value shape follows the property's type. */
export function setProp(node: NodeLike, name: string, v: unknown, state?: StateName | number): void;
export function unwrap(n: NodeLike): dg_node_t;
export function wrap(handle: dg_node_t | null | undefined): Node | null;
export function componentInfo(nameOrKind: string | number): {
  kind: number; name: string; props: string[]; events: string[]; methods: string[]; parts: string[];
};

export function set(node: NodeLike, name: string, v: unknown): void;
export function get(node: NodeLike, name: string): unknown;
export function call(node: NodeLike, method: string | number, ...args: Array<number | boolean>): number | boolean | null;
export function listen(node: NodeLike, event: string | number, fn: EventHandler): Unsubscribe;

/** JS-supplied data source for table (cell) or list/lazy/grid (bind). */
export interface Provider {
  count(): number;
  key?(i: number): number;
  type?(i: number): number;
  bind?(i: number, cell: Node | null, built: number): void;
  cell?(i: number, col: number, cell: Node | null, rebind: boolean): void;
}
export function provider(node: NodeLike, p: Provider | null): void;

/** One JS object per node: handle + kind, with sugar methods for the kind's declared methods. */
export class Node {
  constructor(handle: dg_node_t, kind?: number);
  handle: dg_node_t;
  kind: number;
  readonly kindName: string;
  /** set("text", "x") or set({ text: "x", rowHeight: 40, onSelect: fn }) */
  set(props: { [k: string]: unknown }): this;
  set(name: string, v: unknown): this;
  get(name: string): any;
  /** Subscribe to a declared event (snake_case name); returns an unsubscribe function. */
  on(event: string, fn: EventHandler): Unsubscribe;
  call(method: string | number, ...args: Array<number | boolean>): any;
  /** A named part of the component as a generic Node, or null. */
  part(name: string): Node | null;
  /** Raw straight-alpha 32-bit pixels (no encoding) in an IMAGE/BOX node; buf is copied, so it
   * may be reused for the next frame. stride defaults to w*4; format 1 = BGRA8888 (default),
   * 2 = RGBA8888. Returns the status. */
  setImageRGBA(buf: ArrayBuffer | ArrayBufferView, w: number, h: number, stride?: number, format?: number): number;
  remove(): void;
  focus?(): void;
}

export interface ItemSpec {
  key?: string | number; text?: string; shortcut?: string; disabled?: boolean; separator?: boolean; children?: Item[];
}
export type Item = string | [key: string | number, text: string] | ItemSpec;

export interface ColumnSpec {
  title?: string; width?: number; min?: number; max?: number; flex?: number;
  align?: "left" | "center" | "right"; sortable?: boolean; resizable?: boolean;
}

export interface ComponentDef {
  props?: Array<{ name: string; type?: "float" | "bool" | "text" | string | number }>;
  events?: string[];
  methods?: Array<{ name: string; min?: number; max?: number; ret?: string | number }>;
  create?(node: Node): void;
  set_prop?(node: Node, prop: string, value: unknown): void;
  call?(node: Node, method: string, args: unknown[]): unknown;
  [k: string]: unknown;
}
/** An app-defined component kind. Returns a factory like ui.button. */
export function register(name: string, spec?: ComponentDef): (parent: Parent, props?: GenericProps) => Node;
/** dg_component_emit() from a registered component's callbacks. */
export function emit(node: NodeLike, event: string | number, index?: number, key?: number, value?: number): void;
/** dg_create() of a registered kind (name or COMPONENT.*) appended to `parent`. */
export function create(parent: Parent, nameOrKind: string | number, props?: GenericProps): Node;

export function getText(node: NodeLike): string;
export function setText(node: NodeLike, text: string): void;
export function getSlider(node: NodeLike): number;

// --- declarative mounting ---------------------------------------------------------------------
export interface Spec {
  type: string | number;
  key?: string | number;
  props?: { [k: string]: unknown };
  text?: string;
  children?: Spec[];
  ref?(node: dg_node_t): void;
}
export interface Mounted {
  node: dg_node_t; spec: Spec; props: { [k: string]: unknown }; key?: string | number; type: string | number;
  children: Mounted[]; app?: dg_app_t;
}
export function append(app: dg_app_t, parent: NodeLike, spec: Spec): dg_node_t;
export function mount(app: dg_app_t, window: dg_window_t, spec: Spec): Mounted;
export function patch(mounted: Mounted, spec: Spec): void;

// --- events / run loop ------------------------------------------------------------------------
/** target: node/window handle, Node, or null for any. kind: DG_EVENT_* number or short name. */
export function on(target: NodeLike | dg_window_t | null, kind: string | number, fn: EventHandler): Unsubscribe;
export function once(target: NodeLike | dg_window_t | null, kind: string | number): Promise<UiEvent>;
export function dispatch(e: UiEvent): void;
export function run(app: dg_app_t): void;
export function quit(code?: number): void;
export function sleep(ms: number): Promise<void>;
export const env: (name: string) => string | null;
export const argv: string[];

// --- models -----------------------------------------------------------------------------------
export type ModelKey = number | string;
export interface ModelColumn { name: string; type?: "text" | "number" | "image" | "check" | "user" }
export type ModelRow = { parent?: ModelKey; key?: ModelKey; [column: string]: unknown };
export interface Model {
  handle: dg_model_t;
  key(k: ModelKey): number;
  keyName(n: number): ModelKey;
  batch(fn: () => void): void;
  add(row: ModelRow, keyFn?: (r: ModelRow, i: number) => ModelKey): void;
  addMany(rows: ModelRow[], keyFn?: (r: ModelRow, i: number) => ModelKey): void;
  setRows(rows: ModelRow[], keyFn?: (r: ModelRow, i: number) => ModelKey): void;
  update(key: ModelKey, values: { [column: string]: unknown }): void;
  remove(key: ModelKey): void;
  move(key: ModelKey, parent?: ModelKey | null, index?: number): void;
  clear(): void;
  expand(key: ModelKey, on?: boolean): void;
  columnWidth(column: string | number, px: number): void;
  attach(list: NodeLike): void;
  detach(list: NodeLike): void;
  sort(list: NodeLike, column: string | number | null, desc?: boolean): void;
  filter(list: NodeLike, text: string, columns?: Array<string | number>): void;
  count(list: NodeLike, total?: boolean): number;
  keyAt(list: NodeLike, i: number): ModelKey | null;
  indexOf(list: NodeLike, key: ModelKey): number;
  select(list: NodeLike, key: ModelKey): void;
  selected(list: NodeLike): ModelKey | null;
  scrollTo(list: NodeLike, key: ModelKey, align?: number): void;
  destroy(): void;
}
export function model(opts: { columns: ModelColumn[]; tree?: boolean }): Model;

