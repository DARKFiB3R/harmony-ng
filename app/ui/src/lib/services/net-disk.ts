import type { HubHttpClient } from './http';

/** docs/API.md 1.5 `GET /api/net-disk`: the disk on the network (docs/NET_DISK.md). */
export interface NetDiskStatus {
  ok: boolean;
  /** A set-up or switch-off runs: ask again until it ends. */
  busy: boolean;
  state: 'up' | 'connecting' | 'not-ours' | 'no-package' | 'error' | 'off';
  /** The Hub's own words on the state, in English. */
  message?: string;
  /** The disk in use; absent when none is set up. */
  host?: string;
  port?: number;
  export?: string;
  /** Only while the disk answers. */
  total_kb?: number;
  free_kb?: number;
}

export interface NetDiskAddress {
  host: string;
  port: number;
  export: string;
}

export const NET_DISK_PORT = 10809;

export function getNetDisk(http: Pick<HubHttpClient, 'get'>): Promise<NetDiskStatus> {
  return http.get<NetDiskStatus>('/api/net-disk');
}

/** `erase` also formats a disk that holds other data: everything on it is lost. */
export function setUpNetDisk(
  http: Pick<HubHttpClient, 'post'>,
  address: NetDiskAddress,
  erase = false,
): Promise<NetDiskStatus> {
  return http.post<NetDiskStatus>('/api/net-disk', { action: 'setup', ...address, erase });
}

export function turnOffNetDisk(http: Pick<HubHttpClient, 'post'>): Promise<NetDiskStatus> {
  return http.post<NetDiskStatus>('/api/net-disk', { action: 'off' });
}

/** The fields the Hub would refuse (payload/scripts/net_disk.sh, args_ok). */
export function netDiskErrors(host: string, port: string, name: string) {
  return {
    host: !/^[A-Za-z0-9._:][A-Za-z0-9._:-]{0,126}$/.test(host.trim()),
    port: !/^\d{1,5}$/.test(port.trim()) || Number(port) < 1 || Number(port) > 65535,
    name: !/^[A-Za-z0-9._-]{1,63}$/.test(name.trim()),
  };
}
