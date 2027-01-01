import { gzipSync } from 'node:zlib';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { packMessages } from '../i18n/catalog-pack';
import * as i18n from '../i18n/index.svelte';
import en from '../i18n/locales/en';
import { HubHttpClient } from './http';
import {
  checkLocalePack,
  deleteLocalePack,
  installLocalePack,
  installWantedLocale,
  listInstalledLocales,
  uploadLocalePack,
} from './locales';

afterEach(() => {
  vi.restoreAllMocks();
});

function jsonResponse(body: unknown, status = 200): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json' },
  });
}

const englishMessages = packMessages(en, en).messages;

describe('installWantedLocale', () => {
  it('installs the saved language the app could not show, and only then', async () => {
    const http = new HubHttpClient({ fetch: vi.fn() });
    const request = vi.spyOn(http, 'request').mockResolvedValue({ ok: true });
    vi.spyOn(i18n, 'getCatalogKeysHash').mockReturnValue('112233445566');
    const wanted = vi.spyOn(i18n, 'getWantedLocale').mockReturnValue('de');
    await installWantedLocale(http);
    expect(request, 'every language is in this build').not.toHaveBeenCalled();

    vi.spyOn(i18n, 'isOnDemandLocales').mockReturnValue(true);
    vi.spyOn(i18n, 'getLocale').mockReturnValue('en');
    vi.spyOn(i18n, 'isFollowingBrowser').mockReturnValue(false);
    const setLocale = vi.spyOn(i18n, 'setLocale').mockResolvedValue();
    await installWantedLocale(http);
    expect(request).toHaveBeenCalledExactlyOnceWith(
      '/api/locales/de/install',
      expect.objectContaining({ body: { expected_keys_hash: '112233445566' } }),
    );
    expect(setLocale).toHaveBeenCalledExactlyOnceWith('de');

    wanted.mockReturnValue('en');
    await installWantedLocale(http);
    expect(request).toHaveBeenCalledOnce();
  });
});

describe('checkLocalePack', () => {
  it('takes only the pack of the language and of this version', async () => {
    const pack = (code: string, keysHash: string) =>
      new Blob([
        new Uint8Array(gzipSync(JSON.stringify({ code, keysHash, messages: englishMessages }))),
      ]);
    vi.spyOn(i18n, 'getCatalogKeysHash').mockReturnValue('112233445566');
    await expect(checkLocalePack(pack('de', '112233445566'), 'de')).resolves.toBeUndefined();
    await expect(checkLocalePack(pack('fr', '112233445566'), 'de')).rejects.toThrow(
      'another language',
    );
    await expect(checkLocalePack(pack('de', '000000000000'), 'de')).rejects.toThrow(
      'does not match this app version',
    );
  });
});

describe('locales service', () => {
  it('lists installed locales and filters malformed entries', async () => {
    const fetchSpy = vi.fn().mockResolvedValue(
      jsonResponse({
        ok: true,
        locales: [
          { code: 'de', size: 44000, keysHash: 'abc123def456' },
          { code: 42, size: 10 },
          { code: 'fr', size: 'bad' },
        ],
      }),
    );
    const http = new HubHttpClient({ fetch: fetchSpy });

    const list = await listInstalledLocales(http);

    expect(list).toEqual([{ code: 'de', size: 44000, keysHash: 'abc123def456' }]);
    expect(fetchSpy).toHaveBeenCalledWith(
      '/api/locales',
      expect.objectContaining({ method: 'GET' }),
    );
  });

  it('posts install with expected_keys_hash and URL-encoded locale code', async () => {
    const fetchSpy = vi
      .fn()
      .mockResolvedValue(
        jsonResponse({ ok: true, code: 'zh-Hant', size: 42000, keysHash: '112233445566' }),
      );
    const http = new HubHttpClient({ fetch: fetchSpy });

    const res = await installLocalePack(http, 'zh-Hant', '112233445566');

    expect(res).toEqual({ ok: true, code: 'zh-Hant', size: 42000, keysHash: '112233445566' });
    expect(fetchSpy).toHaveBeenCalledWith(
      '/api/locales/zh-Hant/install',
      expect.objectContaining({
        method: 'POST',
        body: JSON.stringify({ expected_keys_hash: '112233445566' }),
      }),
    );
  });

  it('uploads raw gzipped pack with Authorization header and keysHash query param', async () => {
    const fetchSpy = vi
      .spyOn(globalThis, 'fetch')
      .mockResolvedValue(
        jsonResponse({ ok: true, code: 'fr', size: 29, keysHash: 'abcdef012345' }),
      );
    const http = new HubHttpClient({ baseUrl: 'http://hub.local:8089/', token: 'pat_test' });
    const file = new Blob([new Uint8Array([0x1f, 0x8b, 0x08, 0x00])], {
      type: 'application/gzip',
    });

    const res = await uploadLocalePack(http, 'fr', file, 'abcdef012345');

    expect(res.code).toBe('fr');
    expect(fetchSpy).toHaveBeenCalledWith(
      'http://hub.local:8089/api/locales/fr?keysHash=abcdef012345',
      expect.objectContaining({
        method: 'PUT',
        headers: { 'Content-Type': 'application/gzip', Authorization: 'Bearer pat_test' },
      }),
    );
  });

  it('surfaces JSON error messages when upload fails', async () => {
    vi.spyOn(globalThis, 'fetch').mockResolvedValue(
      jsonResponse({ ok: false, error: 'Language pack must be gzipped JSON' }, 400),
    );
    const http = new HubHttpClient();
    const file = new Blob(['plain'], { type: 'text/plain' });

    await expect(uploadLocalePack(http, 'de', file)).rejects.toThrow(
      'Language pack must be gzipped JSON',
    );
  });

  it('sends DELETE for removing an installed locale pack', async () => {
    const fetchSpy = vi.fn().mockResolvedValue(jsonResponse({ ok: true, code: 'nl' }));
    const http = new HubHttpClient({ fetch: fetchSpy });

    await deleteLocalePack(http, 'nl');

    expect(fetchSpy).toHaveBeenCalledWith(
      '/api/locales/nl',
      expect.objectContaining({ method: 'DELETE' }),
    );
  });
});
