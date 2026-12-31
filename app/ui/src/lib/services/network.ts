import { HubError, type HubHttpClient } from './http';
import type { FoundHub } from './hub-scan.svelte';
import type {
  EthernetSaveRequest,
  EthernetSaveResponse,
  NetworkStatus,
  OtherHubsResponse,
  WifiCountryResponse,
  WifiRequest,
  WifiSaveRequest,
  WifiScanResponse,
} from './types';

type WriteHttp = Pick<HubHttpClient, 'post'>;

// A Wi-Fi test or a save that applies waits up to 12 s for the network (docs/API.md 8.2), and a
// scan for the access points to answer: the client's 12 s default would give up first.
const WIFI_TIMEOUT_MS = 30_000;

// A new country reconfigures the radio and waits for the link to come back before it answers.
const WIFI_COUNTRY_TIMEOUT_MS = 45_000;

/** The Hub's network (docs/API.md 1.5). */
export function getNetworkStatus(http: Pick<HubHttpClient, 'get'>): Promise<NetworkStatus> {
  return http.get<NetworkStatus>('/api/network-status');
}

/**
 * The Hub's search for the other Harmony-NG Hubs of its network (docs/API.md 1.11): about 2 s. The
 * page a Hub serves cannot search itself, as the other Hubs refuse its requests.
 */
export function getOtherHubs(
  http: Pick<HubHttpClient, 'get'>,
  signal?: AbortSignal,
): Promise<OtherHubsResponse> {
  return http.get<OtherHubsResponse>('/api/hubs', { signal });
}

// The Hub finishes a search whose page is gone. After a few quick cancels it has enough requests
// waiting and answers 503, until that search ends, at most 2 s later.
const SEARCH_BUSY_RETRY_MS = 1000;
const SEARCH_BUSY_RETRIES = 3;

/** Resolves after `ms`, or as soon as the signal is aborted. */
function delay(ms: number, signal: AbortSignal): Promise<void> {
  return new Promise((resolve) => {
    const done = (): void => {
      clearTimeout(timer);
      signal.removeEventListener('abort', done);
      resolve();
    };
    const timer = setTimeout(done, ms);
    if (signal.aborted) done();
    else signal.addEventListener('abort', done);
  });
}

/** {@link getOtherHubs} as the `find` of a `HubScan`; asks again while the Hub is busy searching. */
export async function findOtherHubs(
  http: Pick<HubHttpClient, 'get'>,
  signal: AbortSignal,
): Promise<FoundHub[]> {
  let answer: OtherHubsResponse | null = null;
  for (let retries = 0; !answer; retries += 1) {
    try {
      answer = await getOtherHubs(http, signal);
    } catch (error) {
      const busy = error instanceof HubError && error.status === 503;
      if (!busy || retries === SEARCH_BUSY_RETRIES) throw error;
      await delay(SEARCH_BUSY_RETRY_MS, signal);
      if (signal.aborted) throw error;
    }
  }
  return answer.hubs.map(({ name, address, port, version }) => ({
    url: `http://${address}:${port}`,
    host: address,
    name: name || null,
    version,
  }));
}

/** Rewrites the whole `ethernet.conf`: a field left out gets its default, not its stored value. */
export function saveEthernet(
  http: WriteHttp,
  request: EthernetSaveRequest,
): Promise<EthernetSaveResponse> {
  return http.post<EthernetSaveResponse>('/api/ethernet-save', request);
}

export function scanWifi(http: Pick<HubHttpClient, 'get'>): Promise<WifiScanResponse> {
  return http.get<WifiScanResponse>('/api/wifi-scan', { timeoutMs: WIFI_TIMEOUT_MS });
}

/**
 * Joins the network: on success the Hub stays on it (a successful test is a switch), on failure
 * it goes back to the network it was on. The previous network stays stored as a fallback.
 */
export function testWifi(http: WriteHttp, request: WifiRequest): Promise<unknown> {
  return http.post('/api/wifi-test', request, { timeoutMs: WIFI_TIMEOUT_MS });
}

/** `apply` and `reboot` test the network first and change nothing when the test fails. */
export function saveWifi(http: WriteHttp, request: WifiSaveRequest): Promise<unknown> {
  return http.post('/api/wifi-save', request, { timeoutMs: WIFI_TIMEOUT_MS });
}

/**
 * Sets the Wi-Fi country, `""` for the world default. When the link does not come back with it,
 * the Hub puts the previous country back and answers `400`.
 */
export function setWifiCountry(http: WriteHttp, country: string): Promise<WifiCountryResponse> {
  return http.post<WifiCountryResponse>(
    '/api/wifi-country',
    { country },
    { timeoutMs: WIFI_COUNTRY_TIMEOUT_MS },
  );
}

/** Removes a fallback network; the Hub's own one and the one in use cannot be forgotten. */
export function forgetWifi(http: WriteHttp, ssid: string): Promise<unknown> {
  return http.post('/api/wifi-forget', { ssid });
}
