import catalogKeys from '../i18n/catalog-keys';
import { unpackLocalePack } from '../i18n/catalog-pack';
import {
  followBrowserLocale,
  getCatalogKeysHash,
  getLocale,
  getWantedLocale,
  isFollowingBrowser,
  isOnDemandLocales,
  setLocale,
} from '../i18n/index.svelte';
import type { HubHttpClient } from './http';

export interface InstalledLocale {
  readonly code: string;
  readonly size: number;
  readonly keysHash?: string;
  readonly sha256?: string;
}

interface InstalledLocalesResponse {
  readonly ok?: boolean;
  readonly locales?: readonly InstalledLocale[];
}

export interface InstallLocaleResponse {
  readonly ok?: boolean;
  readonly code: string;
  readonly size: number;
  readonly sha256?: string;
  readonly keysHash?: string;
}

const INSTALL_TIMEOUT_MS = 30_000;

/** List language packs currently installed on the Hub. */
export async function listInstalledLocales(http: HubHttpClient): Promise<InstalledLocale[]> {
  const response = await http.request<InstalledLocalesResponse>('/api/locales');
  if (!Array.isArray(response?.locales)) return [];
  return response.locales.filter(
    (item): item is InstalledLocale =>
      typeof item?.code === 'string' && typeof item?.size === 'number',
  );
}

/** Download and verify a language pack from the Hub's configured release source. */
export async function installLocalePack(
  http: HubHttpClient,
  code: string,
  expectedKeysHash?: string,
): Promise<InstallLocaleResponse> {
  return http.request<InstallLocaleResponse>(`/api/locales/${encodeURIComponent(code)}/install`, {
    method: 'POST',
    body: expectedKeysHash ? { expected_keys_hash: expectedKeysHash } : {},
    timeoutMs: INSTALL_TIMEOUT_MS,
  });
}

/**
 * Installs the language this device asks for when the app shows another one, because the Hub has no
 * pack for it or an old one: after the update that took the languages out of the app, or after one
 * whose refresh failed. For an administrator; rejects as `installLocalePack` does.
 */
export async function installWantedLocale(http: HubHttpClient): Promise<void> {
  const wanted = getWantedLocale();
  if (!isOnDemandLocales() || getLocale() === wanted) return;
  await installLocalePack(http, wanted, getCatalogKeysHash());
  // another language was picked meanwhile
  if (getWantedLocale() !== wanted) return;
  await (isFollowingBrowser() ? followBrowserLocale() : setLocale(wanted));
}

/** Rejects unless `file` is the gzipped pack of `code` for this version of the app. */
export async function checkLocalePack(file: Blob, code: string): Promise<void> {
  // a browser without it uploads unchecked: the pack is checked again when it loads
  if (typeof DecompressionStream === 'undefined') return;
  const zipped = new Response(await file.arrayBuffer()).body!;
  const text = await new Response(zipped.pipeThrough(new DecompressionStream('gzip'))).text();
  const pack: unknown = JSON.parse(text);
  unpackLocalePack(catalogKeys, getCatalogKeysHash(), pack);
  if ((pack as { code: string }).code !== code)
    throw new Error('The pack is for another language.');
}

/** Upload a gzipped JSON language pack manually (for offline Hubs). */
export async function uploadLocalePack(
  http: HubHttpClient,
  code: string,
  file: Blob | File,
  keysHash?: string,
): Promise<InstallLocaleResponse> {
  const query = keysHash ? `?keysHash=${encodeURIComponent(keysHash)}` : '';
  const body = await file.arrayBuffer();
  const baseUrl = http.baseUrl.replace(/\/+$/, '');
  const headers: Record<string, string> = { 'Content-Type': 'application/gzip' };
  if (http.token) headers.Authorization = http.token;
  const response = await fetch(`${baseUrl}/api/locales/${encodeURIComponent(code)}${query}`, {
    method: 'PUT',
    headers,
    body,
  });
  const text = await response.text();
  let data: unknown;
  try {
    data = text ? JSON.parse(text) : undefined;
  } catch {
    data = undefined;
  }
  if (!response.ok) {
    const msg =
      typeof data === 'object' && data !== null && 'error' in data && typeof data.error === 'string'
        ? data.error
        : text.trim() || `HTTP ${response.status}`;
    throw new Error(msg);
  }
  return data as InstallLocaleResponse;
}

/** Remove an installed non-English language pack from the Hub to free flash space. */
export async function deleteLocalePack(http: HubHttpClient, code: string): Promise<void> {
  await http.request(`/api/locales/${encodeURIComponent(code)}`, { method: 'DELETE' });
}
