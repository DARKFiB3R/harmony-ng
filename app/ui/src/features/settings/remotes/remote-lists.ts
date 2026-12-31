import type { RemoteSlotMap } from '../../../lib/services/types';
import { idsOf } from './stored-ids';

/**
 * The groups of a touch remote's device list and what that remote does not list (docs/API.md 7.6,
 * "deviceGroups", "hiddenDevices" and "hiddenActivities" of a slot map). Pure functions; the page
 * keeps the map, and saves it with the keys.
 */

/** A group of a remote's device list: one row that opens its devices. */
export interface DeviceGroup {
  name: string;
  /** A file of the Hub's icons; without one the remote draws the icon of the group's first device. */
  icon?: string;
  /** Device ids; a device is in one group at most. */
  devices: readonly string[];
}

/** What the remote leaves out of its lists. */
export type HiddenKind = 'devices' | 'activities';

/** What a push takes (RF_DEV_GROUPS_MAX and RF_DEV_GROUP_NAME_SIZE in rf_proto.h). */
export const GROUPS_MAX = 16;
export const GROUP_NAME_BYTES = 18;

const HIDDEN_KEYS = { devices: 'hiddenDevices', activities: 'hiddenActivities' } as const;

/** These keys of a map bind no key. */
export const REMOTE_LIST_KEYS: readonly string[] = ['deviceGroups', ...Object.values(HIDDEN_KEYS)];

const storedGroups = ({ deviceGroups: list }: RemoteSlotMap): readonly unknown[] =>
  Array.isArray(list) ? list : [];

/** An entry of the stored list as a group; null for what is none. */
function groupOf(entry: unknown): DeviceGroup | null {
  const { name, icon, devices } = (entry ?? {}) as Record<string, unknown>;
  if (typeof name !== 'string' || !name) return null;
  return { name, ...(typeof icon === 'string' && icon && { icon }), devices: idsOf(devices) };
}

/** The groups of the map; what is no group is left out, as in a push. */
export const groupsOf = (map: RemoteSlotMap): DeviceGroup[] =>
  storedGroups(map).flatMap((entry) => groupOf(entry) ?? []);

const sameIds = (a: readonly string[], b: readonly string[]): boolean =>
  new Set(a).size === new Set(b).size && a.every((id) => b.includes(id));

function withList(map: RemoteSlotMap, key: string, list: readonly unknown[]): RemoteSlotMap {
  const next: RemoteSlotMap = { ...map };
  if (list.length) next[key] = [...list];
  else delete next[key];
  return next;
}

/**
 * The map with `group` in the place of group `at` of groupsOf(), or last for -1; null takes that
 * group away. Its devices leave the group they were in. What this app does not know of a stored
 * group stays, and a group that is as it was is not written anew.
 */
export function withGroup(
  map: RemoteSlotMap,
  at: number,
  group: DeviceGroup | null,
): RemoteSlotMap {
  const old = groupsOf(map)[at];
  const same =
    old &&
    group &&
    old.name === group.name &&
    old.icon === group.icon &&
    sameIds(old.devices, group.devices);
  if (same) return map;
  let index = 0;
  const list = storedGroups(map).flatMap((entry) => {
    const stored = groupOf(entry);
    if (!stored) return [entry];
    if (index++ === at) {
      if (!group) return [];
      const next: Record<string, unknown> = { ...(entry as object), ...group };
      if (!group.icon) delete next['icon'];
      return [next];
    }
    const kept = stored.devices.filter((id) => !group?.devices.includes(id));
    if (kept.length === stored.devices.length) return [entry];
    return [{ ...(entry as object), devices: kept }];
  });
  return withList(map, 'deviceGroups', group && at < 0 ? [...list, group] : list);
}

/** The map with the devices or activities of `ticks` hidden or shown, and the others as they are. */
export function withTicks(
  map: RemoteSlotMap,
  kind: HiddenKind,
  ticks: ReadonlyMap<string, boolean>,
): RemoteSlotMap {
  const kept = hiddenOf(map, kind).filter((id) => ticks.get(id) !== false);
  return withHidden(map, kind, [...kept, ...[...ticks].flatMap(([id, on]) => (on ? id : []))]);
}

/** Only these lists of a map: what stays when its keys are cleared. */
export const listsOf = (map: RemoteSlotMap): Record<string, unknown> =>
  Object.fromEntries(Object.entries(map).filter(([key]) => REMOTE_LIST_KEYS.includes(key)));

/** The ids of the devices or activities the remote does not list. */
export const hiddenOf = (map: RemoteSlotMap, kind: HiddenKind): string[] =>
  idsOf(map[HIDDEN_KEYS[kind]]);

/** The map with these devices or activities hidden, and no others. */
export const withHidden = (
  map: RemoteSlotMap,
  kind: HiddenKind,
  ids: readonly string[],
): RemoteSlotMap =>
  sameIds(hiddenOf(map, kind), ids) ? map : withList(map, HIDDEN_KEYS[kind], [...new Set(ids)]);

/** The map groups devices or hides something. */
export const hasRemoteLists = (map: RemoteSlotMap): boolean =>
  groupsOf(map).length > 0 ||
  hiddenOf(map, 'devices').length > 0 ||
  hiddenOf(map, 'activities').length > 0;

/**
 * The map as text to compare with another: the order of its top-level keys, of the hidden ids and
 * of a group's devices says nothing, nor does an empty list (the Hub leaves one when its last device
 * is deleted), and a change that was undone may leave another one.
 */
export function comparableMap(map: RemoteSlotMap): string {
  const hidden: readonly string[] = Object.values(HIDDEN_KEYS);
  const plain = (key: string): unknown => {
    if (hidden.includes(key)) return idsOf(map[key]).sort();
    if (key !== 'deviceGroups') return map[key];
    return storedGroups(map).map((entry) =>
      groupOf(entry)
        ? { ...(entry as object), devices: idsOf((entry as DeviceGroup).devices).sort() }
        : entry,
    );
  };
  return JSON.stringify(
    Object.keys(map)
      .sort()
      .map((key) => [key, plain(key)] as const)
      .filter(([key, value]) => !REMOTE_LIST_KEYS.includes(key) || (value as unknown[]).length),
  );
}
