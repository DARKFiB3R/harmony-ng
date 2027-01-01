<script lang="ts">
  import Badge from '../../../lib/components/Badge.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import Dialog from '../../../lib/components/Dialog.svelte';
  import { appSnackbar } from '../../../lib/components/snackbar.svelte.js';
  import StatusDot, { type StatusTone } from '../../../lib/components/StatusDot.svelte';
  import SwitchRow from '../../../lib/components/SwitchRow.svelte';
  import { t, type MessageKey } from '../../../lib/i18n/index.svelte';
  import type { HubHttpClient } from '../../../lib/services/http';
  import {
    pluginAction,
    pluginPairing,
    pluginSetup,
    pluginState,
    pullPlugin,
    uninstallPlugin,
    type PluginAction,
    type PluginState,
  } from '../../../lib/services/plugins';
  import type { InstalledPlugin } from '../../../lib/services/types';
  import { addDeviceHref, pluginSetupHref } from './device-wizard';
  import PairingSheet from './PairingSheet.svelte';
  import PluginFrame from './PluginFrame.svelte';
  import { errorMessage } from '../../../lib/util/errors';

  /** One installed plugin (docs/UI_INVENTORY.md 15.01 to 15.03): state, lifecycle and its device. */
  interface Props {
    http: HubHttpClient;
    plugin: InstalledPlugin;
    /** Pulling the files again needs sign-in on, as an install does. */
    canInstall: boolean;
    /** Available update from the marketplace catalog, when already loaded. */
    updateAvailable?: { version: string; rebuild?: boolean } | null;
    onchanged: () => Promise<void>;
  }

  let { http, plugin, canInstall, updateAvailable = null, onchanged }: Props = $props();

  const states: Record<PluginState, { tone: StatusTone; key: MessageKey }> = {
    running: { tone: 'live', key: 'plugins.state_running' },
    stopped: { tone: 'attention', key: 'plugins.state_stopped' },
    unused: { tone: 'inactive', key: 'plugins.state_unused' },
    on_demand: { tone: 'inactive', key: 'plugins.state_on_demand' },
    disabled: { tone: 'inactive', key: 'plugins.state_disabled' },
    incompatible: { tone: 'attention', key: 'plugins.state_incompatible' },
    disk_away: { tone: 'attention', key: 'plugins.state_disk_away' },
  };
  // The snackbar after each action, and the one when the Hub refuses it.
  const outcomes: Record<PluginAction | 'pull' | 'uninstall', [MessageKey, MessageKey]> = {
    start: ['plugins.started', 'plugins.start_failed'],
    stop: ['plugins.stopped', 'plugins.stop_failed'],
    restart: ['plugins.restarted', 'plugins.restart_failed'],
    enable: ['plugins.enabled_done', 'plugins.action_failed'],
    disable: ['plugins.disabled_done', 'plugins.action_failed'],
    pull: ['plugins.pulled', 'plugins.pull_failed'],
    uninstall: ['plugins.uninstalled', 'plugins.uninstall_failed'],
  };

  const stateView = $derived(states[pluginState(plugin)]);
  // The Hub starts it for a command or a pairing: started by hand it would only wait for one.
  const idleOnDemand = $derived(!!plugin.on_demand && !plugin.running);
  const pairing = $derived(pluginPairing(plugin));
  const portField = $derived(
    plugin.device_definition?.config_fields?.find((field) => field.key === 'port'),
  );
  const setupHref = $derived(pluginSetup(plugin) ? pluginSetupHref(plugin.id) : null);
  const deviceHref = $derived(plugin.device_definition ? addDeviceHref(plugin.id) : null);
  const docsUrl = $derived(
    plugin.manifest?.homepage && /^https?:\/\//i.test(plugin.manifest.homepage)
      ? plugin.manifest.homepage
      : null,
  );
  const deviceType = $derived(
    plugin.device_definition?.display_name ?? plugin.device_definition?.device_type,
  );
  const meta = $derived(
    [
      plugin.version ? t('plugins.version', { version: plugin.version }) : '',
      plugin.size_formatted,
      plugin.restarts > 0 ? t('plugins.restarts', { count: plugin.restarts }) : '',
    ]
      .filter(Boolean)
      .join(' · '),
  );

  let busy = $state(false);
  let confirmingUninstall = $state(false);
  let pairingOpen = $state(false);

  async function act(action: keyof typeof outcomes, run: () => Promise<unknown>): Promise<void> {
    const [done, failed] = outcomes[action];
    busy = true;
    try {
      await run();
      appSnackbar().show(t(done, { name: plugin.name }));
    } catch (error) {
      appSnackbar().show(t(failed, { error: errorMessage(error) }));
    }
    // The screen says itself when it cannot read the list again: the card is usable again anyway.
    await onchanged().catch(() => undefined);
    busy = false;
  }

  const lifecycle = (action: PluginAction) =>
    void act(action, () => pluginAction(http, plugin.id, action));
</script>

<PluginFrame name={plugin.name} {meta}>
  {#snippet status()}
    <span class="statuses">
      {#if updateAvailable}
        <Badge
          active
          label={t(updateAvailable.rebuild ? 'updates.rebuild' : 'updates.available')}
        />
      {/if}
      <StatusDot
        tone={stateView.tone}
        label={plugin.running && plugin.pid
          ? t('plugins.state_running_pid', { pid: plugin.pid })
          : t(stateView.key)}
      />
    </span>
  {/snippet}
  {#if plugin.description}<p class="text">{plugin.description}</p>{/if}
  {#if plugin.compatible === false && !plugin.net_disk_away && plugin.incompatible_reason}
    <p class="text">{t('plugins.incompatible', { reason: plugin.incompatible_reason })}</p>
  {/if}
  {#if deviceType}<p class="text">{t('plugins.device_type', { type: deviceType })}</p>{/if}

  {#snippet controls()}
    <SwitchRow
      label={t('plugins.enabled')}
      description={t('plugins.enabled_hint')}
      checked={plugin.enabled}
      disabled={busy}
      onchange={(on) => lifecycle(on ? 'enable' : 'disable')}
    />
  {/snippet}

  {#snippet actions(nameId)}
    {#if plugin.running}
      <Button
        context={nameId}
        size="small"
        variant="tonal"
        disabled={busy}
        onclick={() => lifecycle('stop')}
      >
        {t('plugins.stop')}
      </Button>
    {:else if !idleOnDemand}
      <Button
        context={nameId}
        size="small"
        variant="tonal"
        disabled={busy || !plugin.enabled}
        onclick={() => lifecycle('start')}
      >
        {t('plugins.start')}
      </Button>
    {/if}
    {#if !idleOnDemand}
      <Button
        context={nameId}
        size="small"
        variant="tonal"
        disabled={busy || !plugin.enabled}
        onclick={() => lifecycle('restart')}
      >
        {t('plugins.restart')}
      </Button>
    {/if}
    <Button
      context={nameId}
      size="small"
      variant="tonal"
      disabled={busy || !canInstall}
      title={t('plugins.pull_hint')}
      onclick={() => void act('pull', () => pullPlugin(http, plugin.id))}
    >
      {t('plugins.pull')}
    </Button>
    {#if pairing}
      <Button
        context={nameId}
        size="small"
        variant="tonal"
        disabled={busy || !plugin.enabled}
        onclick={() => (pairingOpen = true)}
      >
        {pairing.button_label || t('plugins.pair')}
      </Button>
    {/if}
    {#if setupHref}
      <a class="link" href={setupHref}>{t('plugins.setup')}</a>
    {/if}
    {#if updateAvailable}
      <!-- Plugins update after the Hub, from the Updates screen (docs/UI_DESIGN.md 10.2). -->
      <Button context={nameId} size="small" variant="text" href="#/settings/updates">
        {t('plugins.update_in_updates', { version: updateAvailable.version })}
      </Button>
    {/if}
    {#if deviceHref}
      <a class="link" href={deviceHref}>{t('plugins.add_device')}</a>
    {/if}
    {#if docsUrl}
      <a class="link" href={docsUrl} target="_blank" rel="noopener noreferrer">
        {t('plugins.docs')}
      </a>
    {/if}
    <Button
      context={nameId}
      size="small"
      variant="text"
      disabled={busy}
      onclick={() => (confirmingUninstall = true)}
    >
      {t('plugins.uninstall')}
    </Button>
  {/snippet}
</PluginFrame>

<Dialog
  open={confirmingUninstall}
  destructive
  title={t('plugins.uninstall_title', { name: plugin.name })}
  message={t('plugins.uninstall_message')}
  confirmLabel={t('plugins.uninstall')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => {
    confirmingUninstall = false;
    void act('uninstall', () => uninstallPlugin(http, plugin.id));
  }}
  oncancel={() => (confirmingUninstall = false)}
/>

{#if pairing}
  <PairingSheet
    {http}
    open={pairingOpen}
    pluginId={plugin.id}
    name={plugin.name}
    {pairing}
    portLabel={portField?.label}
    onclose={() => (pairingOpen = false)}
  />
{/if}

<style>
  .statuses {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: var(--space-2);
  }
</style>
