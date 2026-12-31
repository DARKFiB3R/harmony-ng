import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { mockHubHttp } from '../../test/mock-hub-http';
import { otherHubsFixture } from '../../test/fixtures/network';
import {
  findOtherHubs,
  forgetWifi,
  getNetworkStatus,
  saveEthernet,
  saveWifi,
  scanWifi,
  setWifiCountry,
  testWifi,
} from './network';
import { HubError } from './http';

describe('network requests', () => {
  it('reads and writes the routes of docs/API.md 1.5, 8.2 and 8.3', async () => {
    const http = mockHubHttp(
      async () => ({}),
      async () => ({}),
    );
    const wifi = { ssid: 'HomeNet', password: '', open: false, hidden: false, keep_password: true };
    await getNetworkStatus(http);
    await scanWifi(http);
    await testWifi(http, wifi);
    await saveWifi(http, { ...wifi, apply: 'apply' });
    await forgetWifi(http, 'OldNet');
    await setWifiCountry(http, 'DE');
    await saveEthernet(http, {
      eth_enabled: true,
      eth_fallback_wifi: true,
      eth_mode: 'dhcp',
      eth_ip: '',
      eth_netmask: '255.255.255.0',
      eth_gateway: '',
      eth_dns: '',
    });

    expect(http.get.mock.calls).toEqual([
      ['/api/network-status'],
      ['/api/wifi-scan', { timeoutMs: 30_000 }],
    ]);
    expect(http.post.mock.calls).toEqual([
      ['/api/wifi-test', wifi, { timeoutMs: 30_000 }],
      ['/api/wifi-save', { ...wifi, apply: 'apply' }, { timeoutMs: 30_000 }],
      ['/api/wifi-forget', { ssid: 'OldNet' }],
      ['/api/wifi-country', { country: 'DE' }, { timeoutMs: 45_000 }],
      [
        '/api/ethernet-save',
        {
          eth_enabled: true,
          eth_fallback_wifi: true,
          eth_mode: 'dhcp',
          eth_ip: '',
          eth_netmask: '255.255.255.0',
          eth_gateway: '',
          eth_dns: '',
        },
      ],
    ]);
  });
});

describe('findOtherHubs', () => {
  it("lists the Hubs the page's Hub finds, by their own address and port", async () => {
    const unnamed = { name: '', address: '192.0.2.24', port: 9000, version: '' };
    const http = mockHubHttp(
      async () => ({ ok: true, hubs: [...otherHubsFixture.hubs, unnamed] }),
      async () => ({}),
    );
    const { signal } = new AbortController();

    expect(await findOtherHubs(http, signal)).toEqual([
      { url: 'http://192.0.2.21:8089', host: '192.0.2.21', name: 'Bedroom', version: '4.1.1' },
      { url: 'http://192.0.2.23:8089', host: '192.0.2.23', name: 'Study', version: '4.1.3' },
      { url: 'http://192.0.2.24:9000', host: '192.0.2.24', name: null, version: '' },
    ]);
    // One request, to the page's own Hub, which Cancel can stop.
    expect(http.get.mock.calls).toEqual([['/api/hubs', { signal }]]);
  });

  describe('while the Hub still runs the searches of pages that were left', () => {
    const busy = new HubError('http', 'A search is already running', { status: 503 });
    beforeEach(() => vi.useFakeTimers());
    afterEach(() => vi.useRealTimers());

    function hubBusyFor(times: number) {
      let asked = 0;
      return mockHubHttp(
        async () => {
          asked += 1;
          if (asked <= times) throw busy;
          return otherHubsFixture;
        },
        async () => ({}),
      );
    }

    it('asks again a second later', async () => {
      const http = hubBusyFor(2);
      const found = findOtherHubs(http, new AbortController().signal);
      await vi.advanceTimersByTimeAsync(999);
      expect(http.get).toHaveBeenCalledTimes(1);
      await vi.advanceTimersByTimeAsync(1001);
      expect(await found).toHaveLength(otherHubsFixture.hubs.length);
      expect(http.get).toHaveBeenCalledTimes(3);
    });

    it('fails when the Hub stays busy', async () => {
      const http = hubBusyFor(Infinity);
      const failed = expect(findOtherHubs(http, new AbortController().signal)).rejects.toBe(busy);
      await vi.advanceTimersByTimeAsync(10_000);
      await failed;
      expect(http.get).toHaveBeenCalledTimes(4);
    });

    it('ends at once when cancelled, and does not ask again', async () => {
      const http = hubBusyFor(1);
      const controller = new AbortController();
      const failed = expect(findOtherHubs(http, controller.signal)).rejects.toBe(busy);
      await vi.advanceTimersByTimeAsync(500);
      controller.abort();
      // Without a further second on the clock, and with no timer left behind.
      await failed;
      expect(vi.getTimerCount()).toBe(0);
      await vi.advanceTimersByTimeAsync(10_000);
      expect(http.get).toHaveBeenCalledOnce();
    });
  });

  it('reports any other failure at once', async () => {
    const error = new HubError('http', 'The network could not be searched', { status: 500 });
    const http = mockHubHttp(
      async () => {
        throw error;
      },
      async () => ({}),
    );
    await expect(findOtherHubs(http, new AbortController().signal)).rejects.toBe(error);
    expect(http.get).toHaveBeenCalledOnce();
  });
});
