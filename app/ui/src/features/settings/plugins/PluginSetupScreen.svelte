<script lang="ts">
  import Banner from '../../../lib/components/Banner.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import EmptyState from '../../../lib/components/EmptyState.svelte';
  import Progress from '../../../lib/components/Progress.svelte';
  import { t } from '../../../lib/i18n/index.svelte';
  import { appHubHttp } from '../../../lib/services/app-hub';
  import type { HubHttpClient } from '../../../lib/services/http';
  import {
    fetchPluginSetupSchema,
    getPlugins,
    pluginAction,
    pluginSetup,
    pluginSetupPageUrl,
  } from '../../../lib/services/plugins';
  import type { InstalledPlugin, PluginSetupSchema } from '../../../lib/services/types';
  import { errorMessage } from '../../../lib/util/errors';
  import PluginSetupFrame from './PluginSetupFrame.svelte';
  import PluginSetupSchemaView from './PluginSetupSchema.svelte';

  interface Props {
    params: Record<string, string>;
    http?: HubHttpClient;
  }

  let { params, http = appHubHttp }: Props = $props();

  let plugin = $state.raw<InstalledPlugin | null>(null);
  let loading = $state(true);
  let loadError = $state('');
  let schema = $state.raw<PluginSetupSchema | null>(null);
  let pageUrl = $state<string | null>(null);
  let starting = $state(false);
  let attempt = $state(0);

  async function load(): Promise<void> {
    loading = true;
    loadError = '';
    schema = null;
    pageUrl = null;
    try {
      const list = await getPlugins(http);
      const found = (list.plugins ?? []).find((p) => p.id === params.plugin) ?? null;
      plugin = found;
      if (!found) {
        loadError = t('plugins.setup_not_found');
        return;
      }
      const setup = pluginSetup(found);
      if (!setup) {
        loadError = t('plugins.setup_not_supported');
        return;
      }

      const preferPage = setup.mode === 'page' || (setup.mode !== 'schema' && !!setup.page);
      if (preferPage && setup.page) {
        pageUrl = await pluginSetupPageUrl(http, found.id);
      } else if (Array.isArray(setup.schema?.sections)) {
        schema = setup.schema;
      } else if (setup.schema_url) {
        schema = await fetchPluginSetupSchema(setup.schema_url, setup.schema_sha256);
      } else if (setup.page) {
        pageUrl = await pluginSetupPageUrl(http, found.id);
      } else {
        loadError = t('plugins.setup_not_supported');
      }
    } catch (error) {
      loadError = errorMessage(error);
    } finally {
      loading = false;
    }
  }

  async function startPlugin(): Promise<void> {
    if (!plugin) return;
    starting = true;
    try {
      await pluginAction(http, plugin.id, 'start');
      attempt += 1;
    } catch (error) {
      loadError = errorMessage(error);
    } finally {
      starting = false;
    }
  }

  $effect(() => {
    void params.plugin;
    void attempt;
    void load();
  });
</script>

<div class="setup-screen">
  {#if loading}
    <Progress label={t('plugins.setup_title')} />
  {:else if loadError}
    <EmptyState message={loadError}>
      {#snippet action()}
        <Button variant="tonal" onclick={() => (attempt += 1)}>{t('actions.retry')}</Button>
      {/snippet}
    </EmptyState>
  {:else if plugin}
    <header class="header">
      <h2 class="title">{plugin.manifest?.setup?.title || plugin.name}</h2>
      <p class="subtitle">{t('plugins.version', { version: plugin.version })}</p>
    </header>

    <!-- an unused one is started by its first setup call -->
    {#if !plugin.running && !plugin.unused}
      <Banner
        tone="warning"
        message={t('plugins.setup_not_running')}
        action={plugin.enabled
          ? { label: t('plugins.start'), onclick: () => void startPlugin(), busy: starting }
          : undefined}
      />
    {/if}

    {#if pageUrl !== null}
      <PluginSetupFrame {http} {plugin} src={pageUrl} />
    {:else if schema}
      <PluginSetupSchemaView {http} {plugin} {schema} />
    {/if}
  {/if}
</div>

<style>
  .setup-screen {
    display: flex;
    flex-direction: column;
    gap: var(--space-4);
    max-width: 720px;
    margin: 0 auto;
    padding: var(--space-4);
  }

  .header {
    display: flex;
    flex-direction: column;
    gap: var(--space-1);
  }

  .title {
    margin: 0;
    font-size: var(--size-section-title);
    font-weight: 500;
  }

  .subtitle {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-caption);
  }
</style>
