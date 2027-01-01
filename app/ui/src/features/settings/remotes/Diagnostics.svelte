<script lang="ts">
  import { t } from '../../../lib/i18n/index.svelte';
  import { onDestroy } from 'svelte';
  import type { HubHttpClient } from '../../../lib/services/http';
  import type { RfHttp } from '../../../lib/services/rf';
  let {
    http,
    slot,
    locked,
  }: { http: RfHttp & Partial<Pick<HubHttpClient, 'getBlob'>>; slot: number; locked: boolean } =
    $props();
  type Status = { state: string; capable: boolean; received: number; total: number };
  let source = $state('flight'),
    kb = $state(2),
    message = $state('');
  let status = $state<Status>(),
    loading = $state(false);
  let timer: ReturnType<typeof setTimeout> | undefined;
  let disposed = false;
  let expanded = $state(false);
  const pending = $derived(['waiting', 'requested', 'receiving'].includes(status?.state ?? ''));
  onDestroy(() => {
    disposed = true;
    clearTimeout(timer);
  });
  async function update(action = 'status') {
    clearTimeout(timer);
    loading = true;
    message = '';
    try {
      const path = '/api/rf/diag-' + action + '?slot=' + slot;
      if (action === 'download') {
        if (!http.getBlob) throw Error('Downloads unavailable');
        const blob = await http.getBlob(path);
        if (blob.type.split(';')[0] !== 'application/octet-stream')
          throw Error('No capture available');
        const link = document.createElement('a');
        link.href = URL.createObjectURL(blob);
        link.download = 'remote-' + slot + '.log';
        link.click();
        setTimeout(() => URL.revokeObjectURL(link.href), 30000);
        return;
      }
      const result =
        action === 'status'
          ? await http.get<Status>(path)
          : await http.post<Status>(
              path + (action === 'start' ? '&source=' + source + '&kb=' + kb : ''),
            );
      if (!result?.state || typeof result.capable !== 'boolean')
        throw Error('RF service unavailable');
      status = result;
      if (!disposed && expanded && pending) timer = setTimeout(() => void update(), 2000);
    } catch {
      message = t('remote_diag.error');
    } finally {
      loading = false;
    }
  }
</script>

<details
  ontoggle={(event) => {
    expanded = event.currentTarget.open;
    if (expanded) void update();
    else clearTimeout(timer);
  }}
>
  <summary>{t('remote_diag.title')}</summary>
  {#if expanded}
    <p>
      {t('remote_diag.hint')}
    </p>
    <div>
      <select aria-label={t('remote_diag.source')} bind:value={source} disabled={pending}>
        <option value="flight">{t('remote_diag.flight')}</option>
        <option value="ui">{t('remote_diag.ui')}</option>
        <option value="kernel">{t('remote_diag.kernel')}</option>
        <option value="crash">{t('remote_diag.crash')}</option>
      </select>
      <select aria-label={t('remote_diag.size')} bind:value={kb} disabled={pending}>
        {#each [1, 2, 4, 8, 16, 32, 64] as n (n)}<option value={n}>{n} KiB</option>{/each}
      </select>
      {#if pending}
        <button disabled={loading} onclick={() => update('cancel')}>{t('actions.cancel')}</button>
      {:else}
        <button disabled={loading || locked || !status?.capable} onclick={() => update('start')}>
          {t('remote_diag.collect')}
        </button>
      {/if}
      {#if status?.state === 'ready'}
        <button disabled={loading} onclick={() => update('download')}>
          {t('remote_diag.download')}
        </button>
      {/if}
      <button disabled={loading} onclick={() => update()}>{t('remote_diag.refresh')}</button>
    </div>
    <p aria-live="polite">
      {#if message}{message}
      {:else if status && !status.capable}{t('remote_diag.version')}
      {:else if status?.state === 'waiting'}{t('remote_diag.waiting')}
      {:else if status?.state === 'requested'}{t('remote_diag.sent')}
      {:else if status?.state === 'receiving'}<progress
          aria-label={t('remote_diag.received')}
          value={status.received}
          max={status.total}
        ></progress>
        {status.received} / {status.total}
        {t('remote_diag.bytes')}
      {:else if status?.state === 'ready'}{status.total}
        {t('remote_diag.bytes')}. {t('remote_diag.ready')}
      {:else if status?.state === 'failed'}{t('remote_diag.failed')}
      {/if}
    </p>
  {/if}
</details>

<style>
  details {
    padding: 0.8rem 1rem;
  }
  summary,
  button {
    cursor: pointer;
  }
  div {
    display: flex;
    flex-wrap: wrap;
    gap: 0.5rem;
  }
  p {
    font-size: 0.9em;
    margin: 0.6rem 0;
  }
  button,
  select {
    background: transparent;
    color: inherit;
    padding: 0.5rem;
    border: 1px solid currentColor;
    border-radius: 0.5rem;
  }
  option {
    color: CanvasText;
    background: Canvas;
  }
  button:disabled {
    opacity: 0.5;
    cursor: default;
  }
</style>
