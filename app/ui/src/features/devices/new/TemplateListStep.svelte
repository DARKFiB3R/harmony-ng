<script lang="ts">
  import searchIcon from '@phosphor-icons/core/assets/regular/magnifying-glass.svg?raw';
  import { onMount } from 'svelte';
  import Banner from '../../../lib/components/Banner.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import EmptyState from '../../../lib/components/EmptyState.svelte';
  import Icon from '../../../lib/components/Icon.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { appSnackbar } from '../../../lib/components/snackbar.svelte.js';
  import { t } from '../../../lib/i18n/index.svelte';
  import { phosphorPaths } from '../../../lib/icons/phosphor';
  import { appHubHttp, appInventory } from '../../../lib/services/app-hub';
  import { saveCommands } from '../../../lib/services/commands';
  import { createDevice } from '../../../lib/services/devices';
  import type { TemplateCatalog, TemplateEntry } from '../../../lib/services/device-templates';
  import { errorMessage } from '../../../lib/util/errors';
  import { parseDeviceImport } from '../device-json';
  import { matcher } from '../devices';

  /**
   * The templates of the plugin repository (docs/UI_INVENTORY.md 7.1.05): downloaded once this
   * step opens, searched by name, maker, model and description.
   */
  interface Props {
    catalog: TemplateCatalog;
    /** The template picked, marked in the list. */
    picked: string | undefined;
    /** The template being opened. */
    opening: string | null;
    onpick: (entry: TemplateEntry) => void;
  }

  let { catalog, picked, opening, onpick }: Props = $props();

  let entries = $state.raw<TemplateEntry[] | null>(null);
  let failure = $state('');
  let query = $state('');
  let importing = $state(false);
  let fileInput = $state<HTMLInputElement | null>(null);

  async function importFile(event: Event): Promise<void> {
    const input = event.currentTarget as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    importing = true;
    try {
      const text = await file.text();
      const parsed = parseDeviceImport(text);
      const id = await createDevice(appHubHttp, parsed.device);
      if (parsed.commands.length > 0) {
        await saveCommands(appHubHttp, id, parsed.commands as never[]);
      }
      await appInventory().load();
      appSnackbar().show(`Imported device "${parsed.device.name}".`);
    } catch (error) {
      appSnackbar().show(`Import failed: ${errorMessage(error)}`);
    } finally {
      importing = false;
    }
  }

  async function load(): Promise<void> {
    failure = '';
    try {
      entries = await catalog.index();
    } catch (error) {
      failure = errorMessage(error);
    }
  }

  onMount(() => void load());

  const shown = $derived.by(() => {
    const matches = matcher(query);
    return (entries ?? []).filter((entry) =>
      [entry.name, entry.manufacturer, entry.model, entry.description].some(matches),
    );
  });
  const searchPaths = phosphorPaths(searchIcon);

  function subtitle(entry: TemplateEntry): string {
    return [
      entry.description,
      entry.plugin ? t('device_new.template_plugin', { id: entry.plugin }) : '',
    ]
      .filter(Boolean)
      .join(' · ');
  }

  // The transports a template offers, as the device rows name them; technical names stay as is.
  const transports = (entry: TemplateEntry) =>
    (entry.transports ?? []).map((key) => key.toUpperCase()).join(' · ');
</script>

<div class="import-row">
  <input
    bind:this={fileInput}
    type="file"
    accept="application/json,.json"
    hidden
    onchange={(event) => void importFile(event)}
  />
  <Button variant="tonal" loading={importing} onclick={() => fileInput?.click()}>
    Import device JSON
  </Button>
</div>

{#if failure}
  <Banner
    tone="error"
    message={t('device_new.templates_failed', { error: failure })}
    action={{ label: t('actions.retry'), onclick: () => void load() }}
  />
{:else if entries === null}
  <p class="note" role="status">{t('device_new.templates_loading')}</p>
{:else}
  <TextField type="search" label={t('device_new.template_search')} bind:value={query} />
  {#if shown.length === 0}
    <EmptyState message={t('device_new.templates_none')}>
      {#snippet icon()}<Icon paths={searchPaths} />{/snippet}
    </EmptyState>
  {:else}
    <ListGroup label={t('device_new.templates')}>
      {#each shown as entry (entry.id)}
        <ListRow
          title={entry.name}
          subtitle={subtitle(entry)}
          badge={transports(entry) || undefined}
          value={opening === entry.id
            ? t('device_new.template_opening')
            : picked === entry.id
              ? t('device_new.chosen')
              : undefined}
          disabled={opening !== null}
          chevron
          onclick={() => onpick(entry)}
        />
      {/each}
    </ListGroup>
  {/if}
{/if}

<style>
  .note {
    margin: 0;
    color: var(--text-variant);
  }
</style>
