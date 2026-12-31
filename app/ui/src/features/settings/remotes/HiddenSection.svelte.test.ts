import { render, screen } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { describe, expect, it } from 'vitest';
import type { Activity, Device, RemoteSlotMap } from '../../../lib/services/types';
import HiddenSection from './HiddenSection.svelte';

const devices = [
  { id: '1', name: 'TV', type: 'Television', commands: [] },
  { id: '3', name: 'Lamp', type: 'HomeAssistant', group: 'light', commands: [] },
  { id: '4', name: 'Nowhere', type: 'IR', hideOnRemote: true, commands: [] },
] as unknown as Device[];
const activities = [
  { id: 100, name: 'Watch TV' },
  { id: '-1', name: 'PowerOff' },
] as unknown as Activity[];

function setup(lists: Record<string, unknown> = {}, items = { devices, activities }) {
  let map = $state.raw<RemoteSlotMap>({ activities: {}, ...lists });
  render(HiddenSection, {
    props: {
      ...items,
      get map() {
        return map;
      },
      set map(next) {
        map = next;
      },
    },
  });
  return { map: () => map };
}

const row = (name: RegExp) => screen.getByRole('button', { name });
const press = (name: string) => userEvent.click(screen.getByRole('button', { name }));

describe('HiddenSection', () => {
  it('hides a device in the map, and keeps what it does not show', async () => {
    const { map } = setup({ hiddenDevices: ['4', '9'] });
    expect(row(/^Hidden devices/)).toHaveTextContent('None');
    await userEvent.click(row(/^Hidden devices/));
    expect(screen.queryByRole('checkbox', { name: 'Nowhere' })).toBeNull();
    await userEvent.click(screen.getByRole('checkbox', { name: 'Lamp' }));
    expect(map()['hiddenDevices']).toEqual(['4', '9']);
    await press('Save');
    expect(map()).toEqual({ activities: {}, hiddenDevices: ['4', '9', '3'] });
    expect(row(/^Hidden devices/)).toHaveTextContent('Lamp');
  });

  it('shows an activity again', async () => {
    const { map } = setup({ hiddenActivities: ['100'] });
    expect(row(/^Hidden activities/)).toHaveTextContent('Watch TV');
    await userEvent.click(row(/^Hidden activities/));
    // Power Off, which a migrated configuration has as an activity, is not one to hide.
    expect(screen.queryByRole('checkbox', { name: 'PowerOff' })).toBeNull();
    await userEvent.click(screen.getByRole('checkbox', { name: 'Watch TV' }));
    await press('Save');
    expect(map()).toEqual({ activities: {} });
  });

  it('is not there without a device or an activity', () => {
    setup({}, { devices: [], activities: [] });
    expect(screen.queryByText('Hidden on this remote')).toBeNull();
  });
});
