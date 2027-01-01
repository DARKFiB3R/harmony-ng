<script lang="ts">
  import { onDestroy, onMount } from 'svelte';
  import Banner from '../../../lib/components/Banner.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import Dialog from '../../../lib/components/Dialog.svelte';
  import EmptyState from '../../../lib/components/EmptyState.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import StatusDot from '../../../lib/components/StatusDot.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { t, type MessageKey } from '../../../lib/i18n/index.svelte';
  import { appHubHttp } from '../../../lib/services/app-hub';
  import { HubError, type HubHttpClient } from '../../../lib/services/http';
  import {
    getNetDisk,
    NET_DISK_PORT,
    netDiskErrors,
    setUpNetDisk,
    turnOffNetDisk,
    type NetDiskStatus,
  } from '../../../lib/services/net-disk';
  import { errorMessage } from '../../../lib/util/errors';
  import { formatMegabytes } from '../system/format';

  /**
   * Settings, Network disk (docs/NET_DISK.md): the disk of an NBD server that holds the Hub's icons,
   * plugins, themes and update downloads. Without one, the form that sets it up; with one, its state.
   */
  interface Props {
    http?: Pick<HubHttpClient, 'get' | 'post'>;
    /** Polling interval while a set-up or switch-off runs. */
    pollMs?: number;
  }

  let { http = appHubHttp, pollMs = 2000 }: Props = $props();

  let status = $state.raw<NetDiskStatus | null>(null);
  let unsupported = $state(false);
  let failure = $state('');
  let acting = $state(false);
  let confirming = $state<'erase' | 'off' | null>(null);
  let tried = $state(false);
  let host = $state('');
  let port = $state(String(NET_DISK_PORT));
  let name = $state('');
  let timer: ReturnType<typeof setTimeout> | undefined;
  let destroyed = false;

  const busy = $derived(acting || status?.busy === true);
  const inUse = $derived(status?.host !== undefined);
  const errors = $derived(netDiskErrors(host, port, name));
  const invalid = $derived(errors.host || errors.port || errors.name);

  const problems: Partial<Record<NetDiskStatus['state'], MessageKey>> = {
    'not-ours': 'net_disk.not_ours',
    'no-package': 'net_disk.no_package',
    connecting: 'net_disk.no_answer',
    error: 'net_disk.failed',
  };
  const problem = $derived(status && !busy ? problems[status.state] : undefined);

  async function load(): Promise<void> {
    clearTimeout(timer);
    try {
      status = await getNetDisk(http);
      failure = '';
    } catch (error) {
      if (!status && error instanceof HubError && error.status === 404) {
        unsupported = true;
        return;
      }
      // one failed request does not end the polling of a set-up
      if (!status?.busy) failure = t('net_disk.load_failed', { error: errorMessage(error) });
    }
    // a disk that does not answer can be back at any time
    if (!destroyed && status && (status.busy || (inUse && status.state !== 'up')))
      timer = setTimeout(() => void load(), status.busy ? pollMs : pollMs * 5);
  }

  async function act(run: () => Promise<NetDiskStatus>): Promise<void> {
    clearTimeout(timer);
    acting = true;
    try {
      status = await run();
      failure = '';
    } catch (error) {
      failure = t('net_disk.action_failed', { error: errorMessage(error) });
    }
    acting = false;
    if (!failure) timer = setTimeout(() => void load(), pollMs);
  }

  function setUp(erase: boolean): void {
    tried = true;
    if (invalid) return;
    const address = { host: host.trim(), port: Number(port), export: name.trim() };
    void act(() => setUpNetDisk(http, address, erase));
  }

  onMount(() => void load());
  onDestroy(() => {
    destroyed = true;
    clearTimeout(timer);
  });
</script>

{#if unsupported}
  <EmptyState message={t('net_disk.unsupported')} />
{:else if !status}
  {#if failure}
    <EmptyState message={failure}>
      {#snippet action()}
        <Button onclick={() => void load()}>{t('actions.retry')}</Button>
      {/snippet}
    </EmptyState>
  {:else}
    <p class="note" role="status">{t('app.loading')}</p>
  {/if}
{:else}
  <p class="note">{t('net_disk.about')}</p>
  {#if failure}<p class="error" role="alert">{failure}</p>{/if}
  {#if problem}
    <Banner tone="warning" message={t(problem, { error: status.message ?? '' })} />
  {:else if status.message && !busy}
    <Banner tone="warning" message={status.message} />
  {/if}

  {#if busy}
    <p class="note" role="status">{t('net_disk.busy')}</p>
  {:else if inUse}
    <SectionLabel label={t('net_disk.title')} id="net-disk-label" />
    <ListGroup labelledby="net-disk-label">
      <ListRow title={status.export ?? ''} subtitle={`${status.host}:${status.port}`}>
        {#snippet trailing()}
          <StatusDot
            tone={status!.state === 'up' ? 'live' : 'attention'}
            label={t(status!.state === 'up' ? 'net_disk.connected' : 'net_disk.away')}
          />
        {/snippet}
      </ListRow>
      {#if status.total_kb !== undefined && status.free_kb !== undefined}
        <ListRow
          title={t('net_disk.space')}
          subtitle={t('net_disk.space_free', {
            free: formatMegabytes(status.free_kb),
            total: formatMegabytes(status.total_kb),
          })}
        />
      {/if}
    </ListGroup>
    <div class="actions">
      <Button variant="tonal" onclick={() => (confirming = 'off')}>{t('net_disk.turn_off')}</Button>
    </div>
  {:else}
    <SectionLabel label={t('net_disk.server')} id="net-disk-form-label" />
    <form
      class="fields"
      aria-labelledby="net-disk-form-label"
      onsubmit={(event) => {
        event.preventDefault();
        setUp(false);
      }}
    >
      <TextField
        label={t('net_disk.host')}
        autocomplete="off"
        autocapitalize="none"
        placeholder="192.168.1.20"
        error={tried && errors.host ? t('net_disk.host_invalid') : undefined}
        bind:value={host}
      />
      <TextField
        label={t('net_disk.port')}
        autocomplete="off"
        inputmode="numeric"
        error={tried && errors.port ? t('net_disk.port_invalid') : undefined}
        bind:value={port}
      />
      <TextField
        label={t('net_disk.export')}
        hint={t('net_disk.export_hint')}
        autocomplete="off"
        autocapitalize="none"
        placeholder="hub1"
        error={tried && errors.name ? t('net_disk.export_invalid') : undefined}
        bind:value={name}
      />
      <p class="note">{t('net_disk.trust')}</p>
      <div class="actions">
        <Button type="submit">{t('net_disk.use')}</Button>
        {#if status.state === 'not-ours'}
          <Button
            variant="tonal"
            onclick={() => {
              tried = true;
              if (!invalid) confirming = 'erase';
            }}
          >
            {t('net_disk.erase')}
          </Button>
        {/if}
      </div>
    </form>
  {/if}
{/if}

<Dialog
  open={confirming === 'erase'}
  destructive
  title={t('net_disk.erase_title', { name: name.trim(), host: host.trim() })}
  message={t('net_disk.erase_message')}
  confirmLabel={t('net_disk.erase')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => {
    confirming = null;
    setUp(true);
  }}
  oncancel={() => (confirming = null)}
/>
<Dialog
  open={confirming === 'off'}
  title={t('net_disk.off_title')}
  message={t(status?.state === 'up' ? 'net_disk.off_message' : 'net_disk.off_away_message')}
  confirmLabel={t('net_disk.turn_off')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => {
    confirming = null;
    void act(() => turnOffNetDisk(http));
  }}
  oncancel={() => (confirming = null)}
/>

<style>
  .note,
  .error {
    margin: 0 0 var(--space-3);
    font-size: var(--size-body);
    color: var(--text-variant);
  }

  .error {
    color: var(--error);
  }

  .fields {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
  }

  .actions {
    display: flex;
    flex-wrap: wrap;
    gap: var(--space-2);
    margin-top: var(--space-3);
  }
</style>
