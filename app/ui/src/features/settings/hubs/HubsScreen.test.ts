import { render, screen, waitFor, within } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { HubHttpClient } from '../../../lib/services/http';
import type { HubStore } from '../../../lib/services/hub.svelte';
import { HubScan } from '../../../lib/services/hub-scan.svelte';
import { HubsStore } from '../../../lib/services/hubs.svelte';
import { otherHubsFixture } from '../../../test/fixtures/network';
import { memoryStore } from '../../../test/memory-storage';
import HubsScreen from './HubsScreen.svelte';

/** A network where 192.168.4.20 is a Hub named "Den": the scan and the Hub form both reach it. */
function hubAt20() {
  const fetch = vi.fn(async (input: string) => {
    const url = new URL(input);
    if (url.hostname !== '192.168.4.20') throw new TypeError('Failed to fetch');
    return url.pathname === '/health'
      ? Response.json({ status: 'ok', service: 'hub_daemon', version: '4.0.0' })
      : Response.json({ ok: true, hub_name: 'Den' });
  });
  vi.stubGlobal('fetch', fetch);
  return new HubScan({ clientFor: (baseUrl) => new HubHttpClient({ baseUrl, fetch }) });
}

function renderScreen(canChoose = true, snapshot: HubStore['snapshot'] = null) {
  const hubs = new HubsStore(memoryStore());
  const living = hubs.add('Living room', '192.168.4.10');
  hubs.select(living.id);
  const select = vi.fn(async () => true);
  const remove = vi.fn(async () => true);
  const scan = hubAt20();
  render(HubsScreen, { hubs, hub: { snapshot }, canChoose, select, remove, scan });
  return { hubs, living, select, remove, scan };
}

afterEach(() => vi.unstubAllGlobals());

describe('HubsScreen', () => {
  it('marks the active Hub, and connects to another', async () => {
    const { select } = renderScreen();

    const list = screen.getByRole('list', { name: 'Hubs' });
    const living = within(list).getByText('Living room').closest('li')!;
    expect(living).toHaveTextContent('Active');
    expect(living).toHaveTextContent('192.168.4.10:8089');

    await userEvent.click(within(list).getByRole('button', { name: /This Hub/ }));

    expect(select).toHaveBeenCalledWith(null);
  });

  it("keeps the page's Hub named as this Hub while a saved Hub is active", () => {
    // The shell's snapshot then describes the saved Hub, not the page's.
    renderScreen(true, { hub: { hub_name: 'Harmony Hub' } } as HubStore['snapshot']);

    const list = screen.getByRole('list', { name: 'Hubs' });
    expect(within(list).getByRole('button', { name: /This Hub/ })).toBeInTheDocument();
    expect(list).not.toHaveTextContent('Harmony Hub');
  });

  it('has no network scan in a wrapped app that reaches the chosen Hubs alone', () => {
    vi.stubGlobal('__HARMONY_NG_SHELL__', { allowHub: async () => {} });
    renderScreen();

    expect(screen.queryByRole('button', { name: 'Search the network' })).toBeNull();
    expect(screen.getByRole('button', { name: /Add a Hub/ })).toBeVisible();
  });

  it('scans the network and adds a Hub found only once the user says so', async () => {
    const { hubs } = renderScreen();

    await userEvent.click(screen.getByRole('button', { name: 'Search the network' }));
    const add = await screen.findByRole('button', { name: 'Add Den' }, { timeout: 5000 });
    expect(hubs.hubs).toHaveLength(1);

    await userEvent.click(add);
    const sheet = screen.getByRole('dialog', { name: 'Add a Hub' });
    expect(within(sheet).getByLabelText('Name')).toHaveValue('Den');
    await userEvent.click(within(sheet).getByRole('button', { name: 'Test' }));
    expect(within(sheet).getByRole('status')).toHaveTextContent('A Hub answers: version 4.0.0.');
    await userEvent.click(within(sheet).getByRole('button', { name: 'Add' }));

    expect(hubs.hubs.map((hub) => [hub.name, hub.url])).toEqual([
      ['Living room', 'http://192.168.4.10:8089'],
      ['Den', 'http://192.168.4.20:8089'],
    ]);
    expect(screen.getByRole('list', { name: 'On this network' })).toHaveTextContent('Saved');
  });

  it('asks for both a user name and a password, or neither', async () => {
    const { hubs } = renderScreen();

    await userEvent.click(screen.getByRole('button', { name: /Add a Hub/ }));
    const sheet = screen.getByRole('dialog', { name: 'Add a Hub' });
    await userEvent.type(within(sheet).getByLabelText('Address'), '192.168.4.20');
    await userEvent.type(within(sheet).getByLabelText('User name'), 'bob');
    await userEvent.click(within(sheet).getByRole('button', { name: 'Add' }));

    expect(
      within(sheet).getByText('Give both a user name and a password, or neither.'),
    ).toBeVisible();
    expect(hubs.hubs).toHaveLength(1);
  });

  it('tests only a complete login, and drops the answer of a Test the sheet was closed on', async () => {
    renderScreen();
    await userEvent.click(screen.getByRole('button', { name: /Add a Hub/ }));
    let sheet = screen.getByRole('dialog', { name: 'Add a Hub' });
    await userEvent.type(within(sheet).getByLabelText('Address'), '192.168.4.20');
    await userEvent.type(within(sheet).getByLabelText('User name'), 'bob');
    await userEvent.click(within(sheet).getByRole('button', { name: 'Test' }));
    expect(
      within(sheet).getByText('Give both a user name and a password, or neither.'),
    ).toBeVisible();
    expect(within(sheet).queryByRole('status')).toBeNull();

    // The Hub answers this Test only once the sheet was closed and opened again.
    let answer: () => void = () => {};
    vi.stubGlobal(
      'fetch',
      vi.fn(
        () =>
          new Promise<Response>((resolve) => {
            answer = () => resolve(Response.json({ status: 'ok', service: 'hub_daemon' }));
          }),
      ),
    );
    await userEvent.clear(within(sheet).getByLabelText('User name'));
    await userEvent.click(within(sheet).getByRole('button', { name: 'Test' }));
    await userEvent.click(within(sheet).getByRole('button', { name: 'Close' }));
    await userEvent.click(screen.getByRole('button', { name: /Add a Hub/ }));
    sheet = screen.getByRole('dialog', { name: 'Add a Hub' });
    answer();
    await new Promise((resolve) => setTimeout(resolve, 0));
    expect(within(sheet).queryByRole('status')).toBeNull();
    expect(within(sheet).getByRole('button', { name: 'Test' })).toBeEnabled();
  });

  it('deletes a Hub once confirmed', async () => {
    const { living, remove } = renderScreen();

    await userEvent.click(screen.getByRole('button', { name: 'Options for Living room' }));
    await userEvent.click(screen.getByRole('menuitem', { name: 'Delete' }));
    await userEvent.click(
      within(screen.getByRole('alertdialog', { name: 'Delete Living room?' })).getByRole('button', {
        name: 'Delete',
      }),
    );

    expect(remove).toHaveBeenCalledWith(living.id);
  });

  it('uses only the Hub that serves the page where the browser cannot reach another', async () => {
    renderServedPage(async () => Response.json(otherHubsFixture));

    expect(screen.getByRole('list', { name: 'Hubs' }).children).toHaveLength(1);
    expect(screen.queryByRole('button', { name: /Add/ })).toBeNull();
    expect(screen.getByText(/talks only to the Hub that serves it/)).toBeVisible();
    // The other Hubs are a list of their own.
    await screen.findByRole('list', { name: 'On this network' });
    expect(screen.getByRole('list', { name: 'Hubs' }).children).toHaveLength(1);
  });
});

/** The page a Hub serves: `answer` is what that Hub says to `GET /api/hubs`. */
function renderServedPage(answer: (signal: AbortSignal) => Promise<Response>) {
  const fetch = vi.fn((_url: string, init: RequestInit) => answer(init.signal!));
  vi.stubGlobal('fetch', fetch);
  const hubs = new HubsStore(memoryStore());
  const view = render(HubsScreen, { hubs, hub: { snapshot: null }, canChoose: false });
  return { ...view, fetch, hubs };
}

/** Answers `/api/hubs` when told to, and as a browser does when the request is aborted. */
function heldAnswers() {
  const waiting: ((response: Response) => void)[] = [];
  const signals: AbortSignal[] = [];
  const answer = (signal: AbortSignal) =>
    new Promise<Response>((resolve, reject) => {
      signals.push(signal);
      waiting.push(resolve);
      signal.addEventListener('abort', () => reject(new DOMException('aborted', 'AbortError')));
    });
  return { answer, waiting, signals };
}

describe('HubsScreen on a page a Hub serves', () => {
  it('lists the other Hubs of the network as links to their own pages', async () => {
    const { fetch, hubs } = renderServedPage(async () => Response.json(otherHubsFixture));

    const list = await screen.findByRole('list', { name: 'On this network' });
    const links = within(list).getAllByRole('link');
    expect(links.map((link) => link.getAttribute('href'))).toEqual([
      'http://192.0.2.21:8089/',
      'http://192.0.2.23:8089/',
    ]);
    expect(links[0]).toHaveAccessibleName(/^Bedroom\s*192\.0\.2\.21 · 4\.1\.1$/);
    // The same tab, unless the browser is told otherwise: a plain link.
    expect(links.every((link) => !link.hasAttribute('target'))).toBe(true);
    // Nothing is asked of the Hubs found, and nothing is saved.
    expect(fetch.mock.calls.map(([url]) => url)).toEqual(['/api/hubs']);
    expect(within(list).queryByRole('button')).toBeNull();
    expect(hubs.hubs).toEqual([]);
  });

  it('shows the address of a Hub that gives no name or version', async () => {
    renderServedPage(async () =>
      Response.json({
        ok: true,
        hubs: [{ name: '', address: '192.0.2.24', port: 8089, version: '' }],
      }),
    );

    const list = await screen.findByRole('list', { name: 'On this network' });
    expect(within(list).getByRole('link')).toHaveAccessibleName('192.0.2.24');
  });

  it('searches by itself, without an address count, and stops at once', async () => {
    const { answer, waiting, signals } = heldAnswers();
    renderServedPage(answer);

    expect(screen.getByRole('status')).toHaveTextContent('Searching the network…');
    expect(screen.getByRole('progressbar', { name: 'Search progress' })).not.toHaveAttribute(
      'aria-valuenow',
    );
    await userEvent.click(screen.getByRole('button', { name: 'Cancel' }));

    expect(signals[0].aborted).toBe(true);
    expect(screen.getByRole('status')).toHaveTextContent('Search stopped.');
    expect(screen.queryByRole('progressbar')).toBeNull();

    await userEvent.click(screen.getByRole('button', { name: 'Search again' }));
    waiting[1](Response.json(otherHubsFixture));
    expect(await screen.findByRole('list', { name: 'On this network' })).toHaveTextContent(
      'Bedroom',
    );
  });

  it('says that no other Hub was found, and searches again when asked', async () => {
    const answers = [{ ok: true, hubs: [] }, otherHubsFixture];
    const { fetch } = renderServedPage(async () => Response.json(answers.shift()));

    // No address can be entered on this page: its own text, not the one of the apps.
    expect(await screen.findByText(/^No other Hub found\. .*Discovery is on\.$/)).toBeVisible();
    expect(screen.getByRole('status')).not.toHaveTextContent('enter its address');
    await userEvent.click(screen.getByRole('button', { name: 'Search again' }));

    expect(await screen.findByRole('list', { name: 'On this network' })).toBeVisible();
    expect(screen.queryByRole('status')).toBeNull();
    expect(fetch).toHaveBeenCalledTimes(2);
  });

  it('says that the search failed instead of that there is no Hub', async () => {
    renderServedPage(async () =>
      Response.json({ ok: false, error: 'no network' }, { status: 500 }),
    );

    expect(await screen.findByText('The Hub could not search the network.')).toBeVisible();
    expect(screen.queryByText(/No other Hub found/)).toBeNull();
    expect(screen.getByRole('button', { name: 'Search again' })).toBeEnabled();
  });

  it('stops the search when the page is left', async () => {
    const { answer, signals } = heldAnswers();
    const { unmount } = renderServedPage(answer);
    await waitFor(() => expect(signals).toHaveLength(1));

    unmount();

    expect(signals[0].aborted).toBe(true);
  });
});

describe('HubsScreen in a wrapped app that finds the Hubs', () => {
  it('starts no search by itself, and says "No Hub found" also when it fails', async () => {
    const findHubs = vi.fn(async () => Promise.reject(new Error('no network')));
    vi.stubGlobal('__HARMONY_NG_SHELL__', { allowHub: async () => {}, findHubs });
    render(HubsScreen, {
      hubs: new HubsStore(memoryStore()),
      hub: { snapshot: null },
      canChoose: true,
    });

    expect(findHubs).not.toHaveBeenCalled();
    await userEvent.click(screen.getByRole('button', { name: 'Search the network' }));

    expect(
      await screen.findByText('No Hub found. Check that it is on, or enter its address.'),
    ).toBeVisible();
    expect(screen.queryByText('The Hub could not search the network.')).toBeNull();
    expect(findHubs).toHaveBeenCalledOnce();
  });
});
