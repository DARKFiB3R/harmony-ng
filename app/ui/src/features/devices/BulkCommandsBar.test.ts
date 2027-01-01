import { screen, waitFor, within } from '@testing-library/svelte';
import { render } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { afterEach, describe, expect, it } from 'vitest';
import type { HubHttpClient } from '../../lib/services/http';
import type { Device } from '../../lib/services/types';
import DeviceScreenHost from '../../test/harness/DeviceScreenHost.svelte';
import { devicesTab } from '../../test/harness/devices-tab.svelte';
import { usersOf } from './bulk-commands';

const code = '0000 006d 0001 0000 0010 0010';
const tv: Device = {
  id: '5',
  name: 'TV',
  type: 'IR',
  commands: [
    { id: 'c1', name: 'VolumeUp', keyCode: code, raw: code },
    { id: 'c2', name: 'VolumeDown', keyCode: 'G:NEC:1', raw: code },
    { id: 'c3', name: 'Mute', keyCode: code, raw: code },
    {
      id: 'c4',
      name: 'Louder',
      transport: 'macro',
      macroSteps: [{ type: 'command', command: 'VolumeUp', commandId: 'c1' }],
    },
  ],
};
const activity = {
  id: '9',
  name: 'Watch TV',
  order: 1,
  deviceIds: ['5'],
  startSequence: [{ type: 'Command', deviceId: '5', command: 'Mute' }],
  stopSequence: [],
};

async function select(post = async (): Promise<unknown> => ({ ok: true, count: 2 })) {
  window.history.replaceState(null, '', '#/devices/5/commands');
  const tab = devicesTab([tv]);
  tab.http.get.mockImplementation((async (path: string) =>
    path === '/api/activities' ? { activities: [activity] } : { ok: true, layouts: {} }) as never);
  tab.http.post.mockImplementation(post);
  render(DeviceScreenHost, {
    params: { id: '5' },
    inventory: tab.inventory,
    hub: tab.hub,
    session: { role: 'admin' },
    sender: tab.sender,
    http: tab.http as unknown as HubHttpClient,
  });
  await userEvent.click(await screen.findByRole('button', { name: 'Select' }));
  return tab.http;
}
const row = (name: RegExp) =>
  within(screen.getByRole('list', { name: 'Commands' })).getByRole('button', { name });

afterEach(() => window.history.replaceState(null, '', '#/'));

describe('BulkCommandsBar', () => {
  it('selects what the search shows, and says what it hides', async () => {
    const http = await select();
    await userEvent.click(row(/^Mute/));
    expect(row(/^Mute/)).toHaveAttribute('aria-pressed', 'true');
    expect(http.post).not.toHaveBeenCalled();

    await userEvent.type(screen.getByRole('searchbox', { name: 'Search commands' }), 'volume');
    await userEvent.click(screen.getByRole('button', { name: 'Select all' }));
    expect(screen.getByText('2 selected')).toBeVisible();
    expect(screen.getByText('1 more is hidden by the search and left out.')).toBeVisible();
  });

  it('names what uses the commands, and deletes them with one call', async () => {
    const http = await select();
    await userEvent.click(row(/^VolumeUp/));
    await userEvent.click(row(/^Mute/));
    await userEvent.click(screen.getByRole('button', { name: 'Delete selected' }));
    const dialog = await screen.findByRole('alertdialog', { name: 'Delete 2 commands?' });
    expect(within(dialog).getByText('Still used by Watch TV and Louder.')).toBeVisible();
    await userEvent.click(within(dialog).getByRole('button', { name: 'Delete' }));
    expect(http.post).toHaveBeenCalledExactlyOnceWith('/api/command-delete', {
      deviceId: '5',
      commandIds: ['c1', 'c3'],
    });
    await waitFor(() => expect(screen.getByRole('button', { name: 'Select' })).toBeVisible());
  });

  it('deletes one by one on a Hub without the list, past a command that is gone', async () => {
    const answers = [{ ok: false }, { ok: false }, { ok: true }];
    const http = await select(async () => answers.shift());
    await userEvent.click(row(/^VolumeUp/));
    await userEvent.click(row(/^Mute/));
    await userEvent.click(screen.getByRole('button', { name: 'Delete selected' }));
    const dialog = await screen.findByRole('alertdialog');
    await userEvent.click(within(dialog).getByRole('button', { name: 'Delete' }));
    await waitFor(() => expect(http.post).toHaveBeenCalledTimes(3));
    expect(http.post).toHaveBeenLastCalledWith('/api/command-delete', {
      deviceId: '5',
      command: 'Mute',
      commandId: 'c3',
    });
  });

  it('changes only infrared commands, and only what is turned on', async () => {
    const http = await select();
    await userEvent.click(screen.getByRole('button', { name: 'Select all' }));
    await userEvent.click(screen.getByRole('button', { name: 'Change infrared' }));
    const dialog = screen.getByRole('dialog', { name: 'Change 3 infrared commands' });
    expect(
      within(dialog).getByText('1 selected command is not infrared and stays as it is.'),
    ).toBeVisible();
    expect(within(dialog).getByRole('button', { name: 'Save' })).toBeDisabled();
    await userEvent.click(within(dialog).getByRole('switch', { name: 'Repeats' }));
    await userEvent.click(within(dialog).getByRole('button', { name: 'More repeats' }));
    await userEvent.click(within(dialog).getByRole('button', { name: 'Save' }));

    await waitFor(() => expect(http.post).toHaveBeenCalledTimes(2));
    expect(http.post).toHaveBeenNthCalledWith(1, '/api/commands-batch', {
      deviceId: '5',
      commands: [
        { name: 'VolumeUp', commandId: 'c1', raw: code, repeats: 4 },
        { name: 'Mute', commandId: 'c3', raw: code, repeats: 4 },
      ],
    });
    // Its two codes differ, which a batch would make one.
    expect(http.post).toHaveBeenNthCalledWith(2, '/api/command-save', {
      deviceId: '5',
      commandId: 'c2',
      name: 'VolumeDown',
      repeats: 4,
      oldName: 'VolumeDown',
    });
  });

  it('finds no user of a command nothing sends', () => {
    expect(usersOf(tv, [tv.commands[1] as never], [activity], [tv])).toEqual([]);
  });
});
