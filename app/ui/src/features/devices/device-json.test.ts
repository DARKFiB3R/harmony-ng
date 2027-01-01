import { describe, expect, it } from 'vitest';
import type { Device } from '../../lib/services/types';
import { buildDeviceExport, DeviceFileError, leftOut, parseDeviceImport } from './device-json';

const device: Device = {
  id: '30',
  name: 'Living TV',
  type: 'Combined',
  manufacturer: 'Example',
  model: 'P1',
  icon: 'tv',
  controlPort: 5,
  transports: ['ir', 'http', 'plugin'],
  plugin: 'demo-tv',
  plugins: { 'demo-tv': { host: '192.0.2.20', token: 'secret' } },
  config: { host: '192.0.2.20', token: 'secret' },
  http: { netHost: '192.0.2.20', netPort: 8080, httpUser: 'secret' },
  interKeyDelay: 150,
  pressMinRepeats: 0,
  repeatPerHold: true,
  isPowerAlwaysOn: false,
  inputs: [{ name: 'HDMI 1', command: 'Input1' }],
  powerOnSequence: [{ type: 'Command', deviceId: '30', command: 'Input1' }],
  bdaddr: 'AA:BB:CC:DD:EE:FF',
  commands: [
    { id: 'c_1', name: 'Input1', keyCode: '0000 006d', raw: '0000 006d', transport: 'ir' },
    {
      id: 'c_2',
      name: 'Query',
      transport: 'http',
      httpPath: '/q',
      httpHeaders: [{ name: 'X-Key', value: 'secret' }],
    },
    {
      id: 'c_3',
      name: 'Both',
      transport: 'macro',
      macroSteps: [{ type: 'command', command: 'Input1', commandId: 'c_1' }],
    },
  ],
};
const file = (changes: object) => JSON.stringify({ ...buildDeviceExport(device), ...changes });
const keyOf = (text: string) => {
  try {
    parseDeviceImport(text);
  } catch (error) {
    return (error as DeviceFileError).key;
  }
  return undefined;
};

describe('device files', () => {
  it('brings back what it wrote, sequences included, without what is private', () => {
    const text = JSON.stringify(buildDeviceExport(device));
    expect(text).not.toMatch(/secret|192\.0\.2|AA:BB/);
    expect(parseDeviceImport(text)).toEqual({
      name: 'Living TV',
      type: 'Combined',
      manufacturer: 'Example',
      model: 'P1',
      icon: 'tv',
      controlPort: 5,
      transports: ['ir', 'http', 'plugin'],
      plugin: 'demo-tv',
      plugins: { 'demo-tv': {} },
      http: { netPort: 8080 },
      interKeyDelay: 150,
      pressMinRepeats: 0,
      repeatPerHold: true,
      isPowerAlwaysOn: false,
      inputs: [{ name: 'HDMI 1', command: 'Input1' }],
      commands: [
        device.commands[0],
        { id: 'c_2', name: 'Query', transport: 'http', httpPath: '/q' },
        device.commands[2],
      ],
    });
  });

  it('names what it leaves out', () => {
    expect(leftOut(device)).toEqual([
      'device_file.out_network',
      'device_file.out_plugin',
      'device_file.out_bluetooth',
      'device_file.out_power',
    ]);
    expect(leftOut({ id: '1', name: 'Lamp', type: 'IR', commands: [] })).toEqual([]);
  });

  it('takes only a device file of a version it knows', () => {
    expect(keyOf('{')).toBe('device_file.not_device');
    expect(keyOf('{"name":"TV","type":"IR"}')).toBe('device_file.not_device');
    expect(keyOf(file({ kind: 'other' }))).toBe('device_file.not_device');
    expect(keyOf(file({ device: { type: 'IR' } }))).toBe('device_file.not_device');
    expect(keyOf(file({ schema: 2 }))).toBe('device_file.newer');
    expect(keyOf(file({}))).toBeUndefined();
  });

  it('never takes a private field or an id from a file made by hand', () => {
    const made = { name: 'TV', type: 'IR', id: '1', deviceId: '1', bdaddr: 'x', commands: [] };
    expect(parseDeviceImport(file({ device: made }))).toEqual({
      name: 'TV',
      type: 'IR',
      manufacturer: '',
      model: '',
      icon: '',
      commands: [],
    });
  });
});
