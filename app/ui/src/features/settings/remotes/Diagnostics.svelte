<script lang="ts">
  import { t } from '../../../lib/i18n/index.svelte';
  import { untrack } from 'svelte';
  import Disclosure from '../../../lib/components/Disclosure.svelte';
  import SelectField from '../../../lib/components/SelectField.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import Progress from '../../../lib/components/Progress.svelte';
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
    kb = $state('2'),
    message = $state('');
  let status = $state<Status>(),
    loading = $state(false);
  let timer: ReturnType<typeof setTimeout> | undefined;
  let generation = 0;
  let expanded = $state(false);
  const pending = $derived(['waiting', 'requested', 'receiving'].includes(status?.state ?? ''));
  $effect(() => {
    if (!expanded) return;
    untrack(() => void update());
    return () => {
      generation++;
      clearTimeout(timer);
    };
  });
  async function update(action = 'status') {
    clearTimeout(timer);
    // A user action supersedes any in-flight status read.
    const current = ++generation;
    loading = action !== 'status';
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
      if (current === generation) status = result;
    } catch {
      if (current === generation) message = t('remote_diag.error');
    } finally {
      if (current === generation) {
        loading = false;
        if (expanded && pending) timer = setTimeout(() => void update(), 2000);
      }
    }
  }
</script>

<Disclosure title={t('remote_diag.title')} bind:open={expanded}>
  {#if expanded}
    <p>{t('remote_diag.hint')}</p>
    <SelectField
      label={t('remote_diag.source')}
      bind:value={source}
      disabled={pending}
      options={[
        { value: 'flight', label: t('remote_diag.flight') },
        { value: 'ui', label: t('remote_diag.ui') },
        { value: 'kernel', label: t('remote_diag.kernel') },
        { value: 'crash', label: t('remote_diag.crash') },
      ]}
    />
    <SelectField
      label={t('remote_diag.size')}
      bind:value={kb}
      disabled={pending}
      options={['1', '2', '4', '8', '16', '32', '64'].map((value) => ({
        value,
        label: value + ' KiB',
      }))}
    />
    <div class="actions">
      {#if pending}
        <Button disabled={loading} onclick={() => update('cancel')}>{t('actions.cancel')}</Button>
      {:else}
        <Button disabled={loading || locked || !status?.capable} onclick={() => update('start')}>
          {t('remote_diag.collect')}
        </Button>
      {/if}
      {#if status?.state === 'ready'}
        <Button disabled={loading} onclick={() => update('download')}>
          {t('remote_diag.download')}
        </Button>
      {/if}
      <Button variant="outlined" disabled={loading} onclick={() => update()}>
        {t('remote_diag.refresh')}
      </Button>
    </div>
    <div aria-live="polite">
      {#if message}{message}
      {:else if status && !status.capable}{t('remote_diag.version')}
      {:else if status?.state === 'waiting'}{t('remote_diag.waiting')}
      {:else if status?.state === 'requested'}{t('remote_diag.sent')}
      {:else if status?.state === 'receiving'}<Progress
          variant="stepped"
          label={t('remote_diag.received')}
          value={status.received}
          max={status.total}
        />
        {status.received} / {status.total}
        {t('remote_diag.bytes')}
      {:else if status?.state === 'ready'}{status.total}
        {t('remote_diag.bytes')}. {t('remote_diag.ready')}
      {:else if status?.state === 'failed'}{t('remote_diag.failed')}
      {/if}
    </div>
  {/if}
</Disclosure>

<style>
  .actions {
    display: flex;
    flex-wrap: wrap;
    gap: var(--space-2);
  }
</style>
