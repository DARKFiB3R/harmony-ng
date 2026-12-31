import { fireEvent, render, screen, waitFor, within } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { flushSync } from 'svelte';
import { describe, expect, it, vi } from 'vitest';
import type { IconPickerHttp } from '../../../lib/components/IconPicker.svelte';
import type { Device, RemoteSlotMap } from '../../../lib/services/types';
import DeviceGroupsSection from './DeviceGroupsSection.svelte';
import type { DeviceGroup } from './remote-lists';

const devices = [
  { id: '1', name: 'TV', type: 'Television', commands: [] },
  { id: '2', name: 'Strip', type: 'Plugin', commands: [] },
  { id: '3', name: 'Lamp', type: 'HomeAssistant', group: 'light', commands: [] },
  { id: '4', name: 'Hidden', type: 'IR', hideOnRemote: true, commands: [] },
] as unknown as Device[];

function setup(
  options: { groups?: DeviceGroup[]; devices?: Device[]; lists?: Record<string, unknown> } = {},
) {
  let map = $state.raw<RemoteSlotMap>({
    activities: {},
    ...(options.groups && { deviceGroups: options.groups }),
    ...options.lists,
  });
  const pickerHttp = {
    baseUrl: '',
    get: vi.fn(async (path: string) => (path === '/api/icons' ? ['bulb_on.png'] : [])),
    post: vi.fn(),
    request: vi.fn(async () => ({ ok: true })),
    getBlob: vi.fn(async () => new Blob(['png'], { type: 'image/png' })),
  } as unknown as IconPickerHttp;
  const { rerender } = render(DeviceGroupsSection, {
    props: {
      devices: options.devices ?? devices,
      pickerHttp,
      get map() {
        return map;
      },
      set map(next) {
        map = next;
      },
    },
  });
  const reload = (groups: DeviceGroup[]) => {
    map = { ...map, deviceGroups: groups };
    flushSync();
  };
  return { map: () => map, groups: () => map['deviceGroups'], rerender, reload };
}

const row = (name: RegExp) => screen.findByRole('button', { name });
const nameField = () => screen.getByRole<HTMLInputElement>('textbox', { name: 'Name' });
const press = (name: string) => userEvent.click(screen.getByRole('button', { name }));
const tickOf = (name: string) => screen.getByRole<HTMLInputElement>('checkbox', { name });

describe('DeviceGroupsSection', () => {
  it('makes a group of any devices, Home Assistant ones too', async () => {
    const { groups } = setup();
    await userEvent.click(await row(/^Add group/));
    expect(screen.queryByRole('checkbox', { name: 'Hidden' })).toBeNull();
    await userEvent.type(nameField(), ' Wled ');
    await userEvent.click(tickOf('Lamp'));
    await userEvent.click(tickOf('Strip'));
    expect(groups()).toBeUndefined();
    await press('Save');
    expect(groups()).toEqual([{ name: 'Wled', devices: ['2', '3'] }]);
    expect(await row(/^Wled/)).toHaveTextContent('Strip, Lamp');
  });

  it('says what is wrong with a name, and changes nothing', async () => {
    const lights = [{ name: 'Lights', devices: [] }];
    const { groups } = setup({ groups: lights });
    await userEvent.click(await row(/^Add group/));
    screen.getByRole('button', { name: 'Save' }).focus();
    await press('Save');
    expect(screen.getByText('Enter a name.')).toBeVisible();
    expect(nameField()).toHaveFocus();
    expect(nameField()).toHaveAccessibleDescription('Enter a name.');
    await userEvent.type(nameField(), 'lights');
    expect(screen.getByText('Another group has this name.')).toBeVisible();
    await userEvent.clear(nameField());
    await userEvent.type(nameField(), 'é'.repeat(10));
    expect(screen.getByText(/too long for the remote/)).toBeVisible();
    await userEvent.clear(nameField());
    await userEvent.type(nameField(), 'a<b');
    expect(screen.getByText('The name cannot contain < or >.')).toBeVisible();
    await press('Save');
    expect(groups()).toEqual(lights);
  });

  it('chooses an icon in a sheet of its own, and keeps the rest of the form', async () => {
    const { groups } = setup({ groups: [{ name: 'Lights', devices: ['3'] }] });
    await userEvent.click(await row(/^Lights/));
    await userEvent.type(nameField(), ' 2');
    await userEvent.click(await row(/^Icon/));
    const tile = await waitFor(() => {
      const found = screen
        .getAllByRole<HTMLInputElement>('radio')
        .find((input) => input.value === 'bulb_on.png');
      expect(found).toBeTruthy();
      return found!;
    });
    await userEvent.click(tile);
    await press('Use this icon');
    expect(nameField().value).toBe('Lights 2');
    await waitFor(() => expect(screen.getByRole('button', { name: /^Icon/ })).toHaveFocus());
    await press('Save');
    expect(groups()).toEqual([{ name: 'Lights 2', icon: 'bulb_on.png', devices: ['3'] }]);
  });

  it('goes back to the icon of the first device', async () => {
    const { groups } = setup({ groups: [{ name: 'Lights', icon: 'bulb_on.png', devices: ['3'] }] });
    await userEvent.click(await row(/^Lights/));
    await userEvent.click(await row(/^Icon/));
    await press('Icon of the first device');
    await press('Save');
    expect(groups()).toEqual([{ name: 'Lights', devices: ['3'] }]);
  });

  it('takes a device out of the group it was in', async () => {
    const { groups } = setup({
      groups: [
        { name: 'Lights', devices: ['2', '3'] },
        { name: 'Cinema', devices: ['1'] },
      ],
    });
    await userEvent.click(await row(/^Cinema/));
    expect(tickOf('Strip')).toHaveAccessibleDescription('Now in Lights');
    await userEvent.click(tickOf('Strip'));
    await press('Save');
    expect(groups()).toEqual([
      { name: 'Lights', devices: ['3'] },
      { name: 'Cinema', devices: ['1', '2'] },
    ]);
  });

  it("takes the icon of the first device in the remote's own order", async () => {
    const icon = async () => (await row(/^Mixed/)).querySelector('svg')!.innerHTML;
    const mixed = [{ name: 'Mixed', devices: ['1', '3'] }];
    setup({ groups: mixed });
    const tv = await icon();
    document.body.innerHTML = '';
    setup({ groups: mixed, lists: { deviceOrder: ['3', '1'] } });
    expect(await icon()).not.toBe(tv);
  });

  it('says so when the remote is too old for groups', async () => {
    const { rerender } = setup();
    await row(/^Add group/);
    expect(screen.queryByText(/too old to show groups/)).toBeNull();
    await rerender({ unsupported: true });
    expect(screen.getByText(/too old to show groups/)).toBeInTheDocument();
  });

  it('deletes a group after a question', async () => {
    const { map, groups } = setup({ groups: [{ name: 'Lights', devices: ['3'] }] });
    await userEvent.click(await row(/^Lights/));
    await press('Delete');
    const question = await screen.findByRole('alertdialog');
    expect(question).toHaveTextContent('Delete Lights?');
    expect(groups()).toHaveLength(1);
    await userEvent.click(within(question).getByRole('button', { name: 'Delete' }));
    expect(map()).toEqual({ activities: {} });
    await waitFor(() => expect(screen.queryByRole('button', { name: /^Lights/ })).toBeNull());
  });

  it('keeps the devices this page does not know, and waits for the list', async () => {
    const two = [
      { name: 'Lights', devices: ['3'] },
      { name: 'Cinema', devices: ['1', '2'] },
    ];
    const { groups, rerender } = setup({ groups: two, devices: [] });
    expect(screen.queryByText(/Device groups/)).toBeNull();
    await rerender({ devices: [devices[0]!] });
    await userEvent.click(await row(/^Cinema/));
    await press('Save');
    expect(groups()).toEqual(two);
  });

  it('keeps the focus on the group after a new name, on the last row after a delete', async () => {
    setup({ groups: [{ name: 'Lights', devices: ['3'] }] });
    await userEvent.click(await row(/^Lights/));
    await userEvent.type(nameField(), ' 2');
    await press('Save');
    await waitFor(() => expect(screen.getByRole('button', { name: /^Lights 2/ })).toHaveFocus());
    await userEvent.click(await row(/^Lights 2/));
    await press('Delete');
    await userEvent.click(screen.getAllByRole('button', { name: 'Delete' }).at(-1)!);
    await waitFor(() => expect(screen.getByRole('button', { name: /^Add group/ })).toHaveFocus());
  });

  it('offers no device the remote hides, but keeps the row of one that was in the group', async () => {
    const { groups } = setup({
      groups: [{ name: 'Lights', devices: ['3', '4'] }],
      lists: { hiddenDevices: ['1'] },
    });
    await userEvent.click(await row(/^Lights/));
    expect(screen.queryByRole('checkbox', { name: 'TV' })).toBeNull();
    await userEvent.click(tickOf('Hidden'));
    expect(tickOf('Hidden')).not.toBeChecked();
    await press('Save');
    expect(groups()).toEqual([{ name: 'Lights', devices: ['3'] }]);
  });

  it('changes the group that was opened when two have one name', async () => {
    const two = [
      { name: 'Lights', devices: ['1'] },
      { name: 'Lights', devices: ['3'] },
    ];
    const { groups } = setup({ groups: two });
    await userEvent.click((await screen.findAllByRole('button', { name: /^Lights/ }))[1]!);
    expect(tickOf('Lamp')).toBeChecked();
    await press('Save');
    expect(screen.getByText('Another group has this name.')).toBeVisible();
    await press('Delete');
    await userEvent.click(screen.getAllByRole('button', { name: 'Delete' }).at(-1)!);
    expect(groups()).toEqual([two[0]]);
  });

  it('follows its group when the map is read again, and closes when it is gone', async () => {
    const lights = { name: 'Lights', devices: ['3'] };
    const cinema = { name: 'Cinema', devices: ['1'] };
    const { groups, reload } = setup({ groups: [lights] });
    await userEvent.click(await row(/^Lights/));
    reload([cinema, lights]);
    await userEvent.click(tickOf('Strip'));
    await press('Save');
    expect(groups()).toEqual([cinema, { name: 'Lights', devices: ['2', '3'] }]);
    // what another browser put in it stays, also when nothing is changed here
    await userEvent.click(await row(/^Lights/));
    const more = [{ name: 'Lights', devices: ['3', '2', '1'] }];
    reload(more);
    await press('Save');
    expect(groups()).toEqual(more);
    reload([cinema, lights]);
    await userEvent.click(await row(/^Lights/));
    reload([cinema]);
    await waitFor(() => expect(screen.queryByRole('textbox', { name: 'Name' })).toBeNull());
    expect(groups()).toEqual([cinema]);
  });

  it('draws the first device when the image of the icon is missing', async () => {
    const icon = async () => (await row(/^Mixed/)).querySelector('.frame')!;
    setup({ groups: [{ name: 'Mixed', icon: 'gone.png', devices: ['1'] }] });
    await fireEvent.error((await icon()).querySelector('img')!);
    const drawn = (await icon()).querySelector('svg')!.innerHTML;
    document.body.innerHTML = '';
    setup({ groups: [{ name: 'Mixed', devices: ['1'] }] });
    expect((await icon()).querySelector('svg')!.innerHTML).toBe(drawn);
  });

  it('offers no Home Assistant device that is no longer exported', async () => {
    const gone = { ...devices[2]!, id: '5', name: 'Gone', ha: { exported: false } };
    setup({ devices: [...devices, gone as unknown as Device] });
    await userEvent.click(await row(/^Add group/));
    expect(tickOf('Lamp')).toBeInTheDocument();
    expect(screen.queryByRole('checkbox', { name: 'Gone' })).toBeNull();
  });

  it('offers no more than sixteen groups', async () => {
    setup({ groups: Array.from({ length: 16 }, (_, i) => ({ name: `G${i}`, devices: [] })) });
    const add = await row(/^Add group/);
    expect(add).toBeDisabled();
    expect(add).toHaveTextContent('A remote can have 16 groups.');
  });
});
