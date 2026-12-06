// Types for the built-in module "drawgui/reactive".
export interface Accessor<T> { (): T; peek(): T; }
export interface Signal<T> extends Accessor<T> {
  set(v: T): T; update(fn: (v: T) => T): T;
  /** Run fn(value) (mutate an array/object in place), then notify regardless of identity. */
  mutate<R>(fn: (v: T) => R): R;
}
export interface Options<T> { /** Equality (default Object.is); `false` = always notify. */ equals?: false | ((a: T, b: T) => boolean); }
export function signal<T>(v: T, opts?: Options<T>): Signal<T>;
/** Downstream only reruns when the value changes per `equals`. */
export function computed<T>(fn: () => T, opts?: Options<T>): Accessor<T>;
/** Runs fn untracked after the enclosing render/Show/For branch is attached (refs fire first); may return a cleanup. */
export function onMount(fn: () => void | (() => void)): void;
/** Runs now and whenever a dependency changes; fn may return a cleanup. Returns dispose. */
export function effect(fn: () => void | (() => void)): () => void;
export function batch<T>(fn: () => T): T;
export function untrack<T>(fn: () => T): T;
export function onCleanup(fn: () => void): void;
export function createRoot<T>(fn: (dispose: () => void) => T): T;
/** Function-valued props (except onXxx handlers) become effects calling node.set(name, value()). */
export function bind<N extends { set(name: any, v?: any): any }>(node: N, props: Record<string, unknown>): N;
