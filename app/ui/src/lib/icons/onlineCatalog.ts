import type { HubHttpClient } from '../services/http';
import { fetchIconViaProxy } from '../services/customIcons';

/** The catalog's sources, in the order they are read. */
const SOURCES = [
  'extra',
  'simple-icons',
  'home-assistant',
  'dashboard-icons',
  'tv-logos',
  'picons',
] as const;
export type IconSourceId = (typeof SOURCES)[number];

/** What a search looks through: one source, all of them, or those with brands (not channels). */
export type IconSourceFilter = IconSourceId | 'brands' | 'all';

function inSource(item: OnlineIconItem, filter: IconSourceFilter): boolean {
  if (filter === 'all') return true;
  if (filter === 'brands') return item.source !== 'tv-logos' && item.source !== 'picons';
  return item.source === filter;
}

export interface OnlineIconItem {
  readonly source: IconSourceId;
  readonly id: string;
  readonly name: string;
  readonly url: string;
  readonly hex?: string;
  readonly country?: string;
  readonly aliases?: readonly string[];
}

export interface CatalogSourceMeta {
  readonly count: number;
  readonly indexUrl: string;
  /** The address of the source's images, with an entry's `{id}` or `{file}` to fill in. */
  readonly urlPattern?: string;
  readonly license: string;
  readonly attributionUrl: string;
}

export interface CatalogManifest {
  readonly version: string;
  readonly generatedAt: string;
  readonly sources: Partial<Record<IconSourceId, CatalogSourceMeta>>;
}

export interface CatalogCacheInfo {
  readonly fetchedAt: number;
  readonly version?: string;
  readonly itemCount: number;
}

export interface SearchOnlineIconsOptions {
  readonly source?: IconSourceFilter;
  readonly country?: string;
  readonly limit?: number;
}

/**
 * The companion catalog repository (Harmony-NG/icon-catalog), through the jsDelivr CDN: cached
 * near the user and not limited as GitHub's raw host is.
 */
export const ICON_CATALOG_BASE_URL =
  'https://cdn.jsdelivr.net/gh/Harmony-NG/icon-catalog@url-patterns';

/** The same files from GitHub itself, read when the CDN does not answer. */
export const ICON_CATALOG_FALLBACK_URL =
  'https://raw.githubusercontent.com/Harmony-NG/icon-catalog/url-patterns';

export const ICON_CATALOG_MANIFEST_URL = `${ICON_CATALOG_BASE_URL}/manifest.json`;

/** Soft cache TTL for downloaded catalog indexes: 7 days. */
export const CATALOG_CACHE_TTL_MS = 7 * 24 * 60 * 60 * 1000;

const DEFAULT_RETRY_AFTER_S = 60;
const MIN_RETRY_AFTER_S = 5;
const MAX_RETRY_AFTER_S = 300;

const CACHE_DB_NAME = 'harmony-ng-icon-catalog';
const CACHE_STORE_NAME = 'catalog';
const CACHE_KEY_DATA = 'index_v2';

/** In-memory cooldown timestamp (epoch ms) set on HTTP 429 responses. */
let retryAfterUntil = 0;

interface CachedCatalogRecord {
  fetchedAt: number;
  manifest: CatalogManifest;
  items: OnlineIconItem[];
  manifestBase?: string;
  manifestEtag?: string;
  etags?: Record<string, string>;
  retryAfterUntil?: number;
}

function hostLabel(base: string): string {
  if (base.includes('jsdelivr')) return 'jsDelivr';
  if (base.includes('githubusercontent.com')) return 'GitHub';
  try {
    return new URL(base).hostname;
  } catch {
    return base;
  }
}

function parseRetryAfterMs(header: string | null, now = Date.now()): number {
  if (header) {
    const trimmed = header.trim();
    if (/^\d+$/.test(trimmed)) {
      const seconds = Math.min(MAX_RETRY_AFTER_S, Math.max(MIN_RETRY_AFTER_S, Number(trimmed)));
      return seconds * 1000;
    }
    const parsedDate = Date.parse(trimmed);
    if (!Number.isNaN(parsedDate)) {
      const rawSeconds = Math.ceil((parsedDate - now) / 1000);
      const seconds = Math.min(MAX_RETRY_AFTER_S, Math.max(MIN_RETRY_AFTER_S, rawSeconds));
      return seconds * 1000;
    }
  }
  return DEFAULT_RETRY_AFTER_S * 1000;
}

function rateLimitError(until: number, now = Date.now()): Error {
  const waitSeconds = Math.max(1, Math.ceil((until - now) / 1000));
  return new Error(`Rate limited (HTTP 429). Try again in ${waitSeconds}s.`);
}

function openCacheDb(): Promise<IDBDatabase> {
  return new Promise((resolve, reject) => {
    if (typeof indexedDB === 'undefined') {
      reject(new Error('IndexedDB unavailable'));
      return;
    }
    const req = indexedDB.open(CACHE_DB_NAME, 1);
    req.onupgradeneeded = () => {
      const db = req.result;
      if (!db.objectStoreNames.contains(CACHE_STORE_NAME)) {
        db.createObjectStore(CACHE_STORE_NAME);
      }
    };
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error ?? new Error('Failed to open icon catalog cache'));
  });
}

async function readCacheRecord(): Promise<CachedCatalogRecord | null> {
  try {
    const db = await openCacheDb();
    return await new Promise<CachedCatalogRecord | null>((resolve) => {
      const tx = db.transaction(CACHE_STORE_NAME, 'readonly');
      const req = tx.objectStore(CACHE_STORE_NAME).get(CACHE_KEY_DATA);
      req.onsuccess = () => {
        const value = req.result as CachedCatalogRecord | undefined;
        resolve(value && Array.isArray(value.items) ? value : null);
      };
      req.onerror = () => resolve(null);
    });
  } catch {
    return null;
  }
}

async function writeCacheRecord(record: CachedCatalogRecord): Promise<void> {
  try {
    const db = await openCacheDb();
    await new Promise<void>((resolve) => {
      const tx = db.transaction(CACHE_STORE_NAME, 'readwrite');
      tx.objectStore(CACHE_STORE_NAME).put(record, CACHE_KEY_DATA);
      tx.oncomplete = () => resolve();
      tx.onerror = () => resolve();
    });
  } catch {
    // Non-fatal: catalog search still works in-memory for the session.
  }
}

export async function getCatalogCacheInfo(): Promise<CatalogCacheInfo | null> {
  const record = await readCacheRecord();
  if (!record) return null;
  return {
    fetchedAt: record.fetchedAt,
    version: record.manifest?.version,
    itemCount: record.items.length,
  };
}

export async function clearCatalogCache(): Promise<void> {
  try {
    const db = await openCacheDb();
    await new Promise<void>((resolve) => {
      const tx = db.transaction(CACHE_STORE_NAME, 'readwrite');
      tx.objectStore(CACHE_STORE_NAME).delete(CACHE_KEY_DATA);
      tx.oncomplete = () => resolve();
      tx.onerror = () => resolve();
    });
  } catch {
    // Ignore environments without IndexedDB.
  }
}

function resolveIndexUrl(url: string, base: string): string {
  if (/^https?:\/\//i.test(url)) return url;
  const clean = url.replace(/^\/+/, '');
  return `${base}/${clean}`;
}

/** A pattern with the entry's `{id}` or `{file}` in it, escaped but for its slashes. */
function fillUrlPattern(pattern: string, id: string, file: unknown): string {
  const path = (value: string) => value.split('/').map(encodeURIComponent).join('/');
  return pattern
    .replace('{id}', () => path(id))
    .replace('{file}', () => path(typeof file === 'string' ? file : id));
}

function normalizeSourceItems(
  source: IconSourceId,
  raw: unknown,
  base: string,
  urlPattern = '',
): OnlineIconItem[] {
  if (!Array.isArray(raw)) return [];
  const items: OnlineIconItem[] = [];
  for (const entry of raw) {
    if (!entry || typeof entry !== 'object') continue;
    const obj = entry as Record<string, unknown>;
    const id = typeof obj.id === 'string' ? obj.id : typeof obj.slug === 'string' ? obj.slug : '';
    const name =
      typeof obj.name === 'string' ? obj.name : typeof obj.title === 'string' ? obj.title : id;
    const url =
      typeof obj.url === 'string'
        ? resolveIndexUrl(obj.url, base)
        : fillUrlPattern(urlPattern, id, obj.file);
    if (!id || !name || !url) continue;
    items.push({
      source,
      id,
      name,
      url,
      hex: typeof obj.hex === 'string' ? obj.hex : undefined,
      country: typeof obj.country === 'string' ? obj.country : undefined,
      aliases: Array.isArray(obj.aliases)
        ? obj.aliases.filter((a): a is string => typeof a === 'string')
        : undefined,
    });
  }
  return items;
}

async function recordRateLimit(
  cached: CachedCatalogRecord | null,
  retryAfterMs: number,
): Promise<void> {
  const until = Date.now() + retryAfterMs;
  retryAfterUntil = Math.max(retryAfterUntil, until);
  if (cached) {
    await writeCacheRecord({ ...cached, retryAfterUntil });
  }
}

type ManifestReadResult = {
  base: string;
  manifest: CatalogManifest;
  etag?: string;
  notModified: boolean;
};

/**
 * The manifest from the CDN, or from GitHub when the CDN cannot give it; the indexes and their
 * relative image addresses are then read from the same place.
 * GitHub's raw host lets a page neither send `If-None-Match` nor read `ETag` and `Retry-After`:
 * in a browser only the CDN's ETags are ever stored, and a 429 from GitHub gives the default wait.
 */
async function readManifest(
  doFetch: typeof fetch,
  signal: AbortSignal | undefined,
  cached: CachedCatalogRecord | null,
): Promise<ManifestReadResult> {
  const errors: string[] = [];
  let maxRetryAfterMs = 0;

  for (const base of [ICON_CATALOG_BASE_URL, ICON_CATALOG_FALLBACK_URL]) {
    const label = hostLabel(base);
    const matchingEtag =
      cached && cached.manifestBase === base && cached.manifestEtag && cached.items.length > 0
        ? cached.manifestEtag
        : undefined;
    try {
      const res = await doFetch(
        `${base}/manifest.json`,
        matchingEtag ? { signal, headers: { 'If-None-Match': matchingEtag } } : { signal },
      );
      if (res.status === 304 && matchingEtag && cached) {
        return {
          base,
          manifest: cached.manifest,
          etag: res.headers.get('ETag') ?? matchingEtag,
          notModified: true,
        };
      }
      if (res.ok) {
        return {
          base,
          manifest: (await res.json()) as CatalogManifest,
          etag: res.headers.get('ETag') ?? undefined,
          notModified: false,
        };
      }
      if (res.status === 429) {
        maxRetryAfterMs = Math.max(
          maxRetryAfterMs,
          parseRetryAfterMs(res.headers.get('Retry-After')),
        );
      }
      errors.push(`${label}: HTTP ${res.status}`);
    } catch (error) {
      if (signal?.aborted) throw error;
      errors.push(`${label}: ${error instanceof Error ? error.message : String(error)}`);
    }
  }

  if (maxRetryAfterMs > 0) {
    await recordRateLimit(cached, maxRetryAfterMs);
  }
  throw new Error(`Catalog manifest request failed (${errors.join('; ')})`);
}

/**
 * Loads the Harmony-NG icon catalog: when the icon picker's Online tab or the catalog match
 * opens, never at app boot. A copy younger than a week comes from the browser's cache.
 * A source that cannot be read is left out, and the catalog is then not cached, so that the next
 * load tries again. It throws only when no source can be read.
 */
export async function loadOnlineCatalog(
  options: { forceRefresh?: boolean; signal?: AbortSignal; fetchImpl?: typeof fetch } = {},
): Promise<{ manifest: CatalogManifest; items: OnlineIconItem[]; fromCache: boolean }> {
  const cached = await readCacheRecord();
  if (!options.forceRefresh && cached && Date.now() - cached.fetchedAt < CATALOG_CACHE_TTL_MS) {
    return { manifest: cached.manifest, items: cached.items, fromCache: true };
  }

  const cooldownUntil = Math.max(retryAfterUntil, cached?.retryAfterUntil ?? 0);
  if (cooldownUntil > Date.now()) {
    throw rateLimitError(cooldownUntil);
  }

  const doFetch = options.fetchImpl ?? globalThis.fetch;
  const manifestResult = await readManifest(doFetch, options.signal, cached);

  const { base, manifest, etag: manifestEtag } = manifestResult;
  const allItems: OnlineIconItem[] = [];
  const nextEtags: Record<string, string> = {};
  let failure: unknown;
  let maxRetryAfterMs = 0;
  let unchanged = manifestResult.notModified;

  // An unchanged manifest says nothing about the indexes: the CDN caches each file on its own.
  for (const source of SOURCES) {
    const meta = manifest.sources?.[source];
    if (!meta?.indexUrl) continue;
    const indexUrl = resolveIndexUrl(meta.indexUrl, base);
    const cachedEtag = cached?.etags?.[indexUrl];
    // The cached items hold image addresses made with the pattern of that time.
    const cachedSourceItems =
      cached &&
      cached.manifestBase === base &&
      cached.manifest?.sources?.[source]?.urlPattern === meta.urlPattern
        ? cached.items.filter((item) => item.source === source)
        : [];
    const sendEtag = cachedEtag && cachedSourceItems.length > 0 ? cachedEtag : undefined;
    try {
      const res = await doFetch(
        indexUrl,
        sendEtag
          ? { signal: options.signal, headers: { 'If-None-Match': sendEtag } }
          : { signal: options.signal },
      );
      if (res.status === 304 && sendEtag) {
        nextEtags[indexUrl] = res.headers.get('ETag') ?? sendEtag;
        for (const item of cachedSourceItems) allItems.push(item);
        continue;
      }
      unchanged = false;
      if (!res.ok) {
        if (res.status === 429) {
          maxRetryAfterMs = Math.max(
            maxRetryAfterMs,
            parseRetryAfterMs(res.headers.get('Retry-After')),
          );
        }
        throw new Error(`Catalog index ${source} request failed (HTTP ${res.status})`);
      }
      const items = normalizeSourceItems(source, await res.json(), base, meta.urlPattern);
      // Such as a new index with an old manifest from the CDN, which has no address pattern yet.
      if (items.length === 0) throw new Error(`Catalog index ${source} has no usable entries`);
      const etag = res.headers.get('ETag');
      if (etag) nextEtags[indexUrl] = etag;
      for (const item of items) allItems.push(item);
    } catch (error) {
      if (options.signal?.aborted) throw error;
      failure = error;
    }
  }

  if (failure && allItems.length === 0) {
    // One limited source must not block the others, so only a load without any icons waits.
    if (maxRetryAfterMs > 0) await recordRateLimit(cached, maxRetryAfterMs);
    throw failure;
  }
  if (!failure) {
    retryAfterUntil = 0;
    await writeCacheRecord({
      fetchedAt: Date.now(),
      manifest,
      items: allItems,
      manifestBase: base,
      manifestEtag,
      etags: nextEtags,
    });
  }

  return { manifest, items: allItems, fromCache: unchanged && !failure };
}

/** Extracts sorted unique country codes from the loaded catalog items. */
export function listCatalogCountries(
  items: readonly OnlineIconItem[],
  source: IconSourceFilter = 'all',
): string[] {
  const set = new Set<string>();
  for (const item of items) {
    if (!inSource(item, source)) continue;
    if (item.country) set.add(item.country);
  }
  return Array.from(set).sort((a, b) => a.localeCompare(b));
}

/** Fast client-side ranked search across loaded catalog entries. */
export function searchOnlineIcons(
  items: readonly OnlineIconItem[],
  query: string,
  options: SearchOnlineIconsOptions = {},
): OnlineIconItem[] {
  const source = options.source ?? 'all';
  const country = options.country?.trim() || '';
  const limit = options.limit ?? 60;
  const needle = query.trim().toLowerCase();

  const matches: Array<{ item: OnlineIconItem; score: number }> = [];
  for (const item of items) {
    if (!inSource(item, source)) continue;
    if (country && item.country !== country) continue;

    if (!needle) {
      matches.push({ item, score: 0 });
      if (matches.length >= limit) break;
      continue;
    }

    const nameLower = item.name.toLowerCase();
    const idLower = item.id.toLowerCase();
    let score = -1;

    if (nameLower === needle || idLower === needle) score = 0;
    else if (nameLower.startsWith(needle)) score = 1;
    else if (idLower.startsWith(needle)) score = 2;
    else if (nameLower.includes(needle)) score = 3;
    else if (idLower.includes(needle)) score = 4;
    else if (item.aliases?.some((a) => a.toLowerCase().includes(needle))) score = 5;

    if (score !== -1) {
      matches.push({ item, score });
    }
  }

  if (needle) {
    matches.sort((a, b) => a.score - b.score || a.item.name.localeCompare(b.item.name));
  }

  return matches.slice(0, limit).map((m) => m.item);
}

/**
 * Fetches an external icon asset via direct browser CORS first, falling back to the
 * Hub's admin-only `/api/custom-icons/proxy-fetch` endpoint when permitted.
 */
export async function fetchIconAssetBlob(
  url: string,
  http: HubHttpClient,
  options: { allowProxy?: boolean; signal?: AbortSignal; fetchImpl?: typeof fetch } = {},
): Promise<Blob> {
  if (!/^https?:\/\//i.test(url)) {
    throw new Error('Only http:// and https:// URLs are supported');
  }

  const doFetch = options.fetchImpl ?? globalThis.fetch;
  try {
    const res = await doFetch(url, { mode: 'cors', signal: options.signal });
    if (res.ok) return await res.blob();
  } catch (error) {
    if (options.signal?.aborted) throw error;
    // CORS or network error — fall back to Hub proxy if allowed.
  }

  if (!options.allowProxy) {
    throw new Error('CORS_BLOCKED_ADMIN_REQUIRED');
  }

  return fetchIconViaProxy(http, url, options.signal);
}
