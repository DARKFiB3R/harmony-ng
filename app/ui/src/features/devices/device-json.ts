import { saveFile } from '../settings/backup/save-file';
import type { NewDevice } from '../../lib/services/devices';
import type { Device, DeviceCommand } from '../../lib/services/types';
import { isRecord } from '../../lib/util/guards';

/** Single-device JSON export envelope (#1367). */
export interface DeviceJsonExport {
  schema: 1;
  kind: 'harmony-ng-device';
  device: {
    name: string;
    manufacturer?: string;
    model?: string;
    type: string;
    icon?: string;
    irPort?: number;
    transports?: readonly string[];
    commands: readonly Record<string, unknown>[];
  };
}

/** Strips hub-internal command identifiers so an export imports cleanly into any Hub. */
function cleanCommand(cmd: string | DeviceCommand): Record<string, unknown> {
  if (typeof cmd === 'string') return { name: cmd };
  const out: Record<string, unknown> = { ...cmd };
  delete out['id'];
  delete out['commandId'];
  return out;
}

/** Builds a portable single-device JSON export object. */
export function buildDeviceExport(device: Device): DeviceJsonExport {
  const payload: DeviceJsonExport['device'] = {
    name: device.name,
    type: device.type,
    commands: device.commands.map(cleanCommand),
  };
  if (device.manufacturer) payload.manufacturer = device.manufacturer;
  if (device.model) payload.model = device.model;
  if (device.icon) payload.icon = device.icon;
  if (typeof device.irPort === 'number') payload.irPort = device.irPort;
  if (Array.isArray(device.transports) && device.transports.length > 0) {
    payload.transports = [...device.transports];
  }
  return {
    schema: 1,
    kind: 'harmony-ng-device',
    device: payload,
  };
}

/** Downloads the device as a `<slug>.device.json` file. */
export function exportDeviceJson(device: Device): void {
  const slug =
    device.name
      .toLowerCase()
      .replace(/[^a-z0-9]+/g, '-')
      .replace(/^-+|-+$/g, '') || 'device';
  saveFile(`${slug}.device.json`, `${JSON.stringify(buildDeviceExport(device), null, 2)}\n`);
}

/** Parses and validates an imported single-device JSON file into a NewDevice draft. */
export function parseDeviceImport(text: string): {
  device: NewDevice;
  commands: Record<string, unknown>[];
} {
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    throw new Error('The selected file is not valid JSON.');
  }
  if (!isRecord(raw)) throw new Error('Expected a JSON object.');

  const inner = isRecord(raw['device']) ? raw['device'] : raw;
  const name = typeof inner['name'] === 'string' ? inner['name'].trim() : '';
  const type = typeof inner['type'] === 'string' ? inner['type'].trim() : '';
  if (!name) throw new Error('Device JSON is missing a name.');
  if (!type) throw new Error('Device JSON is missing a type.');

  const commands = Array.isArray(inner['commands'])
    ? inner['commands'].filter(isRecord).map((cmd) => {
        const copy = { ...cmd };
        delete copy['id'];
        delete copy['commandId'];
        return copy;
      })
    : [];

  const device: NewDevice = {
    name,
    type,
    manufacturer: typeof inner['manufacturer'] === 'string' ? inner['manufacturer'] : '',
    model: typeof inner['model'] === 'string' ? inner['model'] : '',
    icon: typeof inner['icon'] === 'string' ? inner['icon'] : '',
  };

  return { device, commands };
}
