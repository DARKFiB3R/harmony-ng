import { describe, expect, it } from 'vitest';
import type { RemoteSlotMap } from '../../../lib/services/types';
import {
  comparableMap,
  groupsOf,
  hasRemoteLists,
  hiddenOf,
  listsOf,
  withGroup,
  withHidden,
  withTicks,
} from './remote-lists';

const lights = { name: 'Lights', icon: 'bulb_on.png', devices: ['1', '2'] };
const cinema = { name: 'Cinema', devices: ['3', '4'] };
const map = (extra: Record<string, unknown> = {}): RemoteSlotMap => ({
  activities: { '-1': { Home: {} } } as unknown as RemoteSlotMap['activities'],
  ...extra,
});

describe('device groups', () => {
  it('reads the groups, without what is none', () => {
    expect(groupsOf(map())).toEqual([]);
    expect(groupsOf(map({ deviceGroups: 'Lights' }))).toEqual([]);
    const list = [lights, null, { devices: ['3'] }, { name: 'Cinema', icon: 5, devices: [3, '4'] }];
    expect(groupsOf(map({ deviceGroups: list }))).toEqual([lights, cinema]);
    expect(groupsOf(map({ deviceGroups: [{ name: 'New' }] }))).toEqual([
      { name: 'New', devices: [] },
    ]);
  });

  it('changes a group in its place, and its devices leave the others', () => {
    const before = map({ deviceGroups: [lights, cinema] });
    const changed = { name: 'Lamps', devices: ['1', '3'] };
    expect(withGroup(before, 0, changed)).toEqual(
      map({ deviceGroups: [changed, { name: 'Cinema', devices: ['4'] }] }),
    );
    expect(groupsOf(before)).toEqual([lights, cinema]);
  });

  it('adds a new one last', () => {
    const before = map({ deviceGroups: [lights, cinema] });
    const added = { name: 'New', devices: ['2'] };
    const expected = [{ ...lights, devices: ['1'] }, cinema, added];
    expect(groupsOf(withGroup(before, -1, added))).toEqual(expected);
  });

  it('takes one away, and the key with the last one', () => {
    const before = map({ deviceGroups: [lights, cinema] });
    const one = withGroup(before, 0, null);
    expect(groupsOf(one)).toEqual([cinema]);
    expect(withGroup(one, 0, null)).toEqual(map());
  });
});

describe('a stored group list', () => {
  const stored = [null, { ...lights, color: 'red' }, { name: 'Cinema', devices: [3, 4], order: 1 }];
  const before = map({ deviceGroups: stored });

  it('keeps what the app does not know of a group', () => {
    const renamed = withGroup(before, 1, { name: 'Films', devices: ['3', '2'] });
    expect(renamed['deviceGroups']).toEqual([
      null,
      { ...lights, color: 'red', devices: ['1'] },
      { name: 'Films', devices: ['3', '2'], order: 1 },
    ]);
    const plain = { name: lights.name, devices: lights.devices };
    expect(withGroup(before, 0, plain)['deviceGroups']).toEqual([
      null,
      { ...plain, color: 'red' },
      stored[2],
    ]);
  });

  it('is as it was when a group is saved without a change', () => {
    expect(withGroup(before, 1, { name: 'Cinema', devices: ['4', '3'] })).toBe(before);
    const other = map({ deviceGroups: [{ name: 'Cinema', devices: ['3', '4'] }] });
    expect(comparableMap(other)).toBe(
      comparableMap(map({ deviceGroups: [{ ...cinema, devices: [4, 3] }] })),
    );
    expect(comparableMap(other)).not.toBe(
      comparableMap(map({ deviceGroups: [{ ...cinema, devices: ['3'] }] })),
    );
  });
});

describe('what a remote does not list', () => {
  it('is no change when it is hidden again', () => {
    const before = map({ hiddenDevices: ['2', '5'], deviceGroups: [cinema] });
    expect(withHidden(before, 'devices', ['5', '2'])).toBe(before);
    const again = withHidden(withHidden(before, 'devices', []), 'devices', ['5', '2']);
    expect(JSON.stringify(again)).not.toBe(JSON.stringify(before));
    expect(comparableMap(again)).toBe(comparableMap(before));
    expect(comparableMap(withHidden(before, 'devices', ['5']))).not.toBe(comparableMap(before));
  });

  it('is the same map with an empty list or none', () => {
    const none = comparableMap(map());
    expect(
      comparableMap(map({ hiddenDevices: [], hiddenActivities: null, deviceGroups: [] })),
    ).toBe(none);
    expect(comparableMap(map({ deviceOrder: [] }))).not.toBe(none);
  });

  it('changes only what was ticked', () => {
    const ticks = new Map([
      ['2', false],
      ['5', true],
      ['6', false],
    ]);
    const now = map({ hiddenDevices: ['2', '7'] });
    expect(withTicks(now, 'devices', ticks)['hiddenDevices']).toEqual(['7', '5']);
    expect(withTicks(now, 'devices', new Map([['7', true]]))).toBe(now);
  });

  it('is told from a map without any', () => {
    expect(hasRemoteLists(map({ deviceGroups: [], hiddenDevices: [], deviceOrder: ['1'] }))).toBe(
      false,
    );
    expect(hasRemoteLists(map({ deviceGroups: [cinema] }))).toBe(true);
    expect(hasRemoteLists(map({ hiddenActivities: ['7'] }))).toBe(true);
  });

  it('is a list each for devices and activities, gone when nothing is hidden', () => {
    const hidden = withHidden(withHidden(map(), 'devices', ['2', '2', '9']), 'activities', ['7']);
    expect(hidden).toEqual(map({ hiddenDevices: ['2', '9'], hiddenActivities: ['7'] }));
    expect(hiddenOf(hidden, 'devices')).toEqual(['2', '9']);
    expect(hiddenOf(hidden, 'activities')).toEqual(['7']);
    expect(withHidden(withHidden(hidden, 'devices', []), 'activities', [])).toEqual(map());
  });

  it('stays with the groups when the keys are cleared', () => {
    const lists = { deviceGroups: [cinema], hiddenDevices: ['2'], hiddenActivities: ['7'] };
    expect(listsOf(map({ ...lists, deviceOrder: ['3'] }))).toEqual(lists);
  });
});
