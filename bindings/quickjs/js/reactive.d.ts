// Types for the built-in module "drawgui/reactive".
export interface Accessor<T> { (): T; peek(): T; }
export interface Signal<T> extends Accessor<T> { set(v: T): T; update(fn: (v: T) => T): T; }
export function signal<T>(v: T): Signal<T>;
export function computed<T>(fn: () => T): Accessor<T>;
/** Runs now and whenever a dependency changes; fn may return a cleanup. Returns dispose. */
export function effect(fn: () => void | (() => void)): () => void;
export function batch<T>(fn: () => T): T;
export function untrack<T>(fn: () => T): T;
export function onCleanup(fn: () => void): void;
export function createRoot<T>(fn: (dispose: () => void) => T): T;
/** Function-valued props (except onXxx handlers) become effects calling node.set(name, value()). */
export function bind<N extends { set(name: any, v?: any): any }>(node: N, props: Record<string, unknown>): N;
