import { render, screen, waitFor } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { describe, expect, it } from 'vitest';
import { runningPlugin, stoppedPlugin } from '../../../test/fixtures/plugins';
import { mockHubHttp } from '../../../test/mock-hub-http';
import type { InstalledPlugin, PluginSetup, PluginSetupReply } from '../../../lib/services/types';
import { takeDeviceConfig } from './device-wizard';
import PluginSetupScreen from './PluginSetupScreen.svelte';

const schema: PluginSetup = {
  schema: {
    init_action: 'load',
    sections: [
      {
        title: 'TV',
        fields: [
          { key: 'name', label: 'Name', type: 'text', default: 'Living room' },
          { key: 'port', label: 'Port', type: 'number', default: 80 },
          { key: 'zone', label: 'Zone', type: 'number' },
          { key: 'secure', label: 'Secure', type: 'boolean' },
        ],
        actions: [{ id: 'find', label: 'Find the TV', primary: true }],
      },
      { title: 'TV', fields: [] },
    ],
  },
};

function open(plugin: InstalledPlugin, answers: Record<string, PluginSetupReply> = {}) {
  const http = mockHubHttp(
    async () => ({ ok: true, plugins: [plugin] }),
    async (_path: string, body: { action: string }) => answers[body.action] ?? { ok: true },
  );
  render(PluginSetupScreen, { params: { plugin: plugin.id }, http });
  return http;
}

describe('PluginSetupScreen', () => {
  it('shows the schema, runs its actions and offers what they found for a device', async () => {
    const http = open(
      { ...runningPlugin, manifest: { setup: schema } },
      {
        load: { ok: true, data: { values: { name: 'Kitchen' } } },
        find: { ok: true, data: { message: 'Found it', device_config: { host: 'tv', x: 1 } } },
      },
    );
    await waitFor(() => expect(screen.getByLabelText('Name')).toHaveValue('Kitchen'));

    await userEvent.click(screen.getByRole('button', { name: 'Find the TV' }));

    expect(await screen.findByText('Found it')).toBeInTheDocument();
    expect(http.post).toHaveBeenLastCalledWith(
      '/api/plugins/demo-tv/setup',
      { action: 'find', params: { name: 'Kitchen', port: 80, secure: false }, timeout_ms: 10000 },
      expect.anything(),
    );
    expect(screen.getByRole('link', { name: 'Add device' })).toHaveAttribute(
      'href',
      '#/devices/new/plugin/demo-tv',
    );
    expect(takeDeviceConfig('demo-tv')).toEqual({ host: 'tv' });
  });

  it('shows a bundled page from the address the Hub gives', async () => {
    const plugin = { ...runningPlugin, manifest: { setup: { page: 'setup.html' } } };
    const url = '/api/plugins/demo-tv/setup-page?ticket=abc';
    const http = mockHubHttp(
      async () => ({ ok: true, plugins: [plugin] }),
      async () => ({ ok: true, url }),
    );
    Object.assign(http, { baseUrl: 'http://hub.local:8089' });
    render(PluginSetupScreen, { params: { plugin: plugin.id }, http });
    expect(await screen.findByTitle(plugin.name)).toHaveAttribute(
      'src',
      `http://hub.local:8089${url}`,
    );
  });

  it('says why an action failed', async () => {
    open(
      { ...runningPlugin, manifest: { setup: schema } },
      { find: { ok: false, reason: 'No TV answered' } },
    );
    await userEvent.click(await screen.findByRole('button', { name: 'Find the TV' }));
    expect(await screen.findByText('No TV answered')).toBeInTheDocument();
  });

  it('runs nothing while the plugin is stopped, and offers to start it', async () => {
    const http = open({ ...stoppedPlugin, manifest: { setup: schema } });
    expect(await screen.findByText('Start this plugin to run setup actions.')).toBeInTheDocument();
    expect(screen.getByRole('button', { name: 'Find the TV' })).toBeDisabled();
    expect(http.post).not.toHaveBeenCalled();
  });

  it('runs the actions of a plugin that is off because no device uses it', async () => {
    const http = open({ ...stoppedPlugin, unused: true, manifest: { setup: schema } });
    const find = await screen.findByRole('button', { name: 'Find the TV' });
    await waitFor(() => expect(find).toBeEnabled());
    expect(screen.queryByText('Start this plugin to run setup actions.')).not.toBeInTheDocument();
    expect(http.post).toHaveBeenCalledTimes(1); // the schema's first action
  });

  it('says so when the plugin has no usable setup page', async () => {
    open({ ...runningPlugin, manifest: { setup: { schema: {} } as unknown as PluginSetup } });
    expect(
      await screen.findByText('This plugin does not provide a setup page.'),
    ).toBeInTheDocument();
  });
});
