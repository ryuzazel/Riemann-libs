/** Default server used when neither the argument nor RIEMANN_SERVER is set. */
export const DEFAULT_SERVER: string;
/** Resolves with the decrypted JSON as a string. `key` defaults to $RIEMANN_KEY. */
export function fetch(key?: string, server?: string): Promise<string>;
/** Synchronous variant of `fetch`; throws on failure. */
export function fetchSync(key?: string, server?: string): string;

/** An event from `watch()`. `ready`: subscribed. `snapshot`: full data (`data`). `change`: `upsert` are the new or
 *  changed records, `removed` the records that left. `reset`: the data was replaced as a whole. */
export type RiemannEvent =
  | { type: 'ready'; version: number }
  | { type: 'snapshot'; version: number; data: unknown }
  | { type: 'change'; version: number; upsert?: any[]; removed?: any[]; removed_unknown?: number }
  | { type: 'reset'; version: number }
  | { type: 'last'; version: number; record: any };

export interface WatchOptions {
  /** Send the full current data first (event `snapshot`), then the changes. */
  snapshot?: boolean;
  /** Resume after this data version instead of "now". Not together with `snapshot`. */
  since?: number;
  /** Only the newest record (the last one in the list), without downloading the list. Not with `snapshot`/`since`. */
  last?: boolean;
  /** Milliseconds to wait for the subscription. Default 45000. */
  timeout?: number;
}

/** The parsed JSON. */
export function data(key?: string, server?: string): Promise<any>;
/** Only the newest record, once. */
export function last(key?: string, server?: string): Promise<any>;
/** Subscribe to the newest record; read it with `latest()`. */
export function watchLast(key?: string, server?: string): Promise<Watcher>;

export class Watcher implements AsyncIterable<RiemannEvent> {
  /** Newest record (watchLast only); the same one again if nothing newer within `timeoutMs`. */
  latest(timeoutMs?: number): Promise<any>;
  /** Calls `onEvent` for every event until it returns false. */
  listen(onEvent: (ev: RiemannEvent) => boolean | void | Promise<boolean | void>): Promise<void>;
  /** Next event, or `null` if none within `timeoutMs`. Rejects if the subscription stopped. */
  next(timeoutMs?: number): Promise<RiemannEvent | null | undefined>;
  [Symbol.asyncIterator](): AsyncIterator<RiemannEvent>;
  /** Stops watching and the `fetch` child process. */
  close(): Promise<void>;
}

/** Subscribes to changes (only what is new). Resolves once subscribed. */
export function watch(key?: string, server?: string, options?: WatchOptions): Promise<Watcher>;
