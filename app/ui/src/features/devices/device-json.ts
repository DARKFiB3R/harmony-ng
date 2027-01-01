import { saveFile } from '../settings/backup/save-file';
import type { MessageKey } from '../../lib/i18n/index.svelte';
import { commandOf, deviceTransports, type NewDevice } from '../../lib/services/devices';
import type { Device, DeviceCommand } from '../../lib/services/types';
import { isRecord } from '../../lib/util/guards';

/**
 * One device as a file to share (#1367): its commands, and the settings that mean the same on
 * another Hub. What belongs to this Hub or is private stays out ({@link leftOut}).
 */
const KIND = 'harmony-ng-device';
const SCHEMA = 1;

/** The settings of a device (docs/API.md 3.2) that go in the file and are read from it. */
const SETTINGS = [
  'manufacturer',
  'model',
  'icon',
  'controlPort',
  'transports',
  'plugin',
  'interDeviceDelay',
  'interKeyDelay',
  'holdInterKeyDelay',
  'pressMinRepeats',
  'repeatPerHold',
  'powerOnDelay',
  'isPowerAlwaysOn',
  'hideOnRemote',
  'hideInDevicesTab',
  'inputs',
  'inputSwitching',
  'btAutoReconnect',
  'btReconnectDurationSec',
  'btReconnectDelaySec',
  'btKeyHoldMs',
  'btKeepBond',
  'btVendorId',
  'btProductId',
  'mqttEnabled',
  'mqttPulseMs',
  'netPort',
  'netTls',
  'netTlsVerify',
  'netTimeoutMs',
  'tcpCloseDelayMs',
] as const;

/** The same of a combined device's HTTP and TCP connections (3.10). */
const CONNECTION = ['netPort', 'netTls', 'netTlsVerify', 'netTimeoutMs', 'tcpCloseDelayMs'];

function pick(from: Record<string, unknown>, keys: readonly string[]): Record<string, unknown> {
  return Object.fromEntries(
    keys.flatMap((key) =>
      from[key] === undefined || from[key] === null ? [] : [[key, from[key]]],
    ),
  );
}

/** The parts of a device both the export and the import take, read from either. */
function portable(device: Record<string, unknown>): Record<string, unknown> {
  return {
    ...pick(device, SETTINGS),
    ...(isRecord(device['http']) && { http: pick(device['http'], CONNECTION) }),
    ...(isRecord(device['tcp']) && { tcp: pick(device['tcp'], CONNECTION) }),
    // Which plugins, not their settings: those hold addresses and tokens.
    ...(isRecord(device['plugins']) && {
      plugins: Object.fromEntries(Object.keys(device['plugins']).map((id) => [id, {}])),
    }),
  };
}

/** A command without its HTTP headers, which may hold a token. Its id stays: sequences name it. */
function portableCommand(command: Record<string, unknown>): Record<string, unknown> {
  const { httpHeaders, ...rest } = command;
  void httpHeaders;
  return rest;
}

export function buildDeviceExport(device: Device): Record<string, unknown> {
  return {
    schema: SCHEMA,
    kind: KIND,
    device: {
      name: device.name,
      type: device.type,
      ...portable(device),
      commands: device.commands.map((command) => portableCommand({ ...commandOf(command) })),
    },
  };
}

/** What the device has that its file does not, for the user to set again on the other Hub. */
export function leftOut(device: Device): MessageKey[] {
  const filled = (value: unknown) =>
    Array.isArray(value)
      ? value.length > 0
      : isRecord(value)
        ? Object.keys(value).length > 0
        : Boolean(value);
  const commands = device.commands.map(commandOf);
  const parts: [MessageKey, boolean][] = [
    [
      'device_file.out_network',
      deviceTransports(device).includes('network') ||
        filled(device.http) ||
        filled(device.tcp) ||
        commands.some((command) => filled(command.httpHeaders)),
    ],
    [
      'device_file.out_plugin',
      filled(device.config) || Object.values(device.plugins ?? {}).some(filled),
    ],
    ['device_file.out_bluetooth', filled(device.bdaddr) || filled(device.btName)],
    ['device_file.out_mqtt', filled(device.mqttTopic)],
    [
      'device_file.out_power',
      filled(device.powerOnSequence) ||
        filled(device.powerOffSequence) ||
        filled(device.btTriggerCommandName),
    ],
    ['device_file.out_state', filled(device.stateSource) || filled(device.linkedDevices)],
  ];
  return parts.filter(([, there]) => there).map(([key]) => key);
}

/** Downloads the device as a `<name>.device.json` file. */
export function exportDeviceJson(device: Device): void {
  const slug =
    device.name
      .toLowerCase()
      .replace(/[^a-z0-9]+/g, '-')
      .replace(/^-+|-+$/g, '') || 'device';
  saveFile(`${slug}.device.json`, `${JSON.stringify(buildDeviceExport(device), null, 2)}\n`);
}

/** Why a file is no device file; `key` says it to the user. */
export class DeviceFileError extends Error {
  constructor(readonly key: MessageKey) {
    super(key);
    this.name = 'DeviceFileError';
  }
}

/** Reads a device file as the device to create, its commands included. */
export function parseDeviceImport(text: string): NewDevice {
  let file: unknown;
  try {
    file = JSON.parse(text);
  } catch {
    throw new DeviceFileError('device_file.not_device');
  }
  if (!isRecord(file) || file['kind'] !== KIND || !isRecord(file['device'])) {
    throw new DeviceFileError('device_file.not_device');
  }
  if (file['schema'] !== SCHEMA) throw new DeviceFileError('device_file.newer');
  const { name, type, commands, ...settings } = file['device'];
  if (typeof name !== 'string' || !name.trim() || typeof type !== 'string' || !type.trim()) {
    throw new DeviceFileError('device_file.not_device');
  }
  const textOf = (value: unknown) => (typeof value === 'string' ? value : '');
  return {
    ...portable(settings),
    name: name.trim(),
    type: type.trim(),
    manufacturer: textOf(settings['manufacturer']),
    model: textOf(settings['model']),
    icon: textOf(settings['icon']),
    commands: (Array.isArray(commands) ? commands : [])
      .filter(isRecord)
      .map((command) => portableCommand(command) as unknown as DeviceCommand),
  };
}
