import type { Activity, Device, RemoteSlotMap } from '../../../lib/services/types';
import { withActivityKey } from './binding-source';
import { hiddenOf } from './remote-lists';
import { idsOf } from './stored-ids';

/**
 * The order of the devices on a touch remote (docs/API.md 7.6, "deviceOrder" of a slot map): the
 * remote's device list, and each activity's devices on its card. A list names devices to put first;
 * the others follow in the default order (the Hub's device list, or the activity's `deviceIds`).
 * The Hub reads the lists the same way (rf_config_push.c), so a list never has to be complete:
 * an id it does not know or names twice is skipped. Pure functions; the page keeps the map.
 */

/** `items` in `order`: the ones it names first, in its order, then the rest as they were. */
export function applyOrder<T>(items: readonly T[], order: unknown, idOf: (item: T) => string): T[] {
  const rest = [...items];
  const first: T[] = [];
  for (const id of idsOf(order)) {
    const at = rest.findIndex((item) => idOf(item) === id);
    if (at >= 0) first.push(...rest.splice(at, 1));
  }
  return [...first, ...rest];
}

/**
 * A device a touch remote can be pushed: not one with `hideOnRemote`, nor a Home Assistant device
 * that is no longer exported (docs/API.md 12.3), as in rf_push_devices() of rf_config_push.c.
 */
export function pushedToRemotes(device: Device): boolean {
  const { ha } = device as { ha?: { exported?: unknown } };
  return (
    device.hideOnRemote !== true && !(device.type === 'HomeAssistant' && ha?.exported === false)
  );
}

/**
 * The devices with a row of their own in a touch remote's list, in the Hub's order: not
 * `hideOnRemote`, and none that remote hides (`hiddenDevices` of its map). The Home Assistant
 * devices of an export are below one row, so they are left out here.
 */
export function remoteDevices(
  devices: readonly Device[],
  hidden: readonly string[] = [],
): Device[] {
  return devices.filter((device) => {
    const ha = (device as { ha?: { key?: unknown } }).ha;
    if (hidden.includes(String(device.id))) return false;
    return device.hideOnRemote !== true && !(device.type === 'HomeAssistant' && ha?.key);
  });
}

/** The remote's own order of its devices: the map's top-level `deviceOrder`, if any. */
export const slotDeviceOrder = (map: RemoteSlotMap): string[] => idsOf(map['deviceOrder']);

/** The activity's own order of its devices on the remote's card, if any. */
export const activityDeviceOrder = (map: RemoteSlotMap, activityId: string): string[] =>
  idsOf(map.activities?.[activityId]?.['deviceOrder']);

/** The devices of `devices` in the remote's order. */
export function devicesInSlotOrder(map: RemoteSlotMap, devices: readonly Device[]): Device[] {
  return applyOrder(devices, map['deviceOrder'], (device) => String(device.id));
}

/** The activity's device ids in the order its card shows them on this remote. */
export function activityDeviceIds(map: RemoteSlotMap, activity: Activity): string[] {
  const ids = (activity.deviceIds ?? []).map(String);
  return applyOrder(ids, map.activities?.[String(activity.id)]?.['deviceOrder'], (id) => id);
}

/** The activities with their devices in the order of their cards on this remote. */
export function activitiesInSlotOrder(
  map: RemoteSlotMap,
  activities: readonly Activity[],
): Activity[] {
  return activities.map((activity) =>
    activityDeviceOrder(map, String(activity.id)).length
      ? { ...activity, deviceIds: activityDeviceIds(map, activity) }
      : activity,
  );
}

/** The list with the entry at `index` moved by one place; unchanged past either end. */
export function movedId(ids: readonly string[], index: number, delta: -1 | 1): string[] {
  const to = index + delta;
  if (index < 0 || index >= ids.length || to < 0 || to >= ids.length) return [...ids];
  const next = [...ids];
  [next[index], next[to]] = [next[to]!, next[index]!];
  return next;
}

/** `ids`, a new order as shown, with the devices of the old one that the remote hides: each keeps its place. */
function withHiddenKept(map: RemoteSlotMap, old: readonly string[], ids: readonly string[]) {
  const hidden = hiddenOf(map, 'devices');
  const next = [...ids];
  const known = old.filter((id) => hidden.includes(id) || ids.includes(id));
  known.forEach((id, at) => {
    if (!next.includes(id)) next.splice(at, 0, id);
  });
  return next;
}

/**
 * The map with the remote's device order: `ids`, the whole list as shown, or null for the Hub's
 * order (the key goes).
 */
export function withSlotDeviceOrder(
  map: RemoteSlotMap,
  ids: readonly string[] | null,
): RemoteSlotMap {
  const next: RemoteSlotMap = { ...map };
  if (ids?.length) next['deviceOrder'] = withHiddenKept(map, slotDeviceOrder(map), ids);
  else delete next['deviceOrder'];
  return next;
}

/**
 * The map with an activity's device order on the remote: `ids`, or null for the order of its
 * `deviceIds` (the key goes, and an activity entry left empty by that goes too). The keys of the
 * other activities keep resolving as they did (`withActivityKey`).
 */
export function withActivityDeviceOrder(
  map: RemoteSlotMap,
  activityId: string,
  ids: readonly string[] | null,
): RemoteSlotMap {
  const old = activityDeviceOrder(map, activityId);
  const order = ids?.length ? withHiddenKept(map, old, ids) : null;
  return withActivityKey(map, activityId, 'deviceOrder', order);
}
