import { render, screen, waitFor } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { describe, expect, it } from 'vitest';
import { HubError } from '../../../lib/services/http';
import type { NetDiskStatus } from '../../../lib/services/net-disk';
import { mockHubHttp } from '../../../test/mock-hub-http';
import NetworkDiskScreen from './NetworkDiskScreen.svelte';

const off: NetDiskStatus = { ok: true, busy: false, state: 'off' };
const up: NetDiskStatus = {
  ok: true,
  busy: false,
  state: 'up',
  host: '192.0.2.20',
  port: 10809,
  export: 'hub1',
  total_kb: 2048000,
  free_kb: 1024000,
};

/** The Hub's state is the last of `states` once the ones before it were read. */
function renderScreen(...states: (NetDiskStatus | Error)[]) {
  const http = mockHubHttp(
    async (): Promise<unknown> => {
      const next = states.length > 1 ? states.shift() : states[0];
      if (next instanceof Error) throw next;
      return next;
    },
    async (): Promise<unknown> => ({ ...off, busy: true }),
  );
  render(NetworkDiskScreen, { http, pollMs: 5 });
  return http;
}

async function fill(host: string, name: string) {
  await userEvent.type(await screen.findByLabelText(/Server address/), host);
  await userEvent.type(screen.getByLabelText(/Export name/), name);
}

describe('NetworkDiskScreen', () => {
  it('sets a disk up and shows it once the Hub is done', async () => {
    const http = renderScreen(off, { ...off, busy: true }, up);
    await fill('192.0.2.20', 'hub1');
    await userEvent.click(screen.getByRole('button', { name: 'Use this disk' }));

    expect(http.post).toHaveBeenCalledWith('/api/net-disk', {
      action: 'setup',
      host: '192.0.2.20',
      port: 10809,
      export: 'hub1',
      erase: false,
    });
    expect(await screen.findByText('Connected')).toBeInTheDocument();
    expect(screen.getByText('192.0.2.20:10809')).toBeInTheDocument();
  });

  it('sends nothing the Hub would refuse', async () => {
    const http = renderScreen(off);
    await fill('a b', 'x/y');
    await userEvent.click(screen.getByRole('button', { name: 'Use this disk' }));

    expect(await screen.findAllByText(/^Enter /)).toHaveLength(2);
    expect(http.post).not.toHaveBeenCalled();
  });

  it('erases a disk with other data only after a question', async () => {
    const http = renderScreen({ ...off, state: 'not-ours', message: 'other data' });
    await fill('192.0.2.20', 'hub1');
    await userEvent.click(screen.getByRole('button', { name: 'Erase and use' }));
    expect(http.post).not.toHaveBeenCalled();

    const dialog = await screen.findByRole('alertdialog').catch(() => screen.getByRole('dialog'));
    expect(dialog).toHaveTextContent('hub1');
    const confirm = [...dialog.querySelectorAll('button')].find((b) =>
      b.textContent?.includes('Erase and use'),
    )!;
    await userEvent.click(confirm);
    expect(http.post).toHaveBeenCalledWith(
      '/api/net-disk',
      expect.objectContaining({ erase: true }),
    );
  });

  it('says that a disk in use is away', async () => {
    renderScreen({ ...up, state: 'connecting', total_kb: undefined, free_kb: undefined });
    expect(await screen.findByText('Away')).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'Stop using it' })).toBeInTheDocument();
  });

  it('says why a disk stays in use', async () => {
    renderScreen({ ...up, message: 'Still in use: 900 KB needed' });
    expect(await screen.findByText(/900 KB needed/)).toBeInTheDocument();
  });

  it('says that an older Hub cannot use one', async () => {
    renderScreen(new HubError('http', 'Not found', { status: 404 }));
    await waitFor(() => expect(screen.getByText(/cannot use a network disk/)).toBeInTheDocument());
  });
});
