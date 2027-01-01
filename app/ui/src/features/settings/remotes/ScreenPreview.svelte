<script lang="ts">
  import Button from '../../../lib/components/Button.svelte';
  import { t } from '../../../lib/i18n/index.svelte';
  import type { HubHttpClient } from '../../../lib/services/http';
  import { getRemotePluginPackage } from '../../../lib/services/remote-plugins';
  import {
    loadRemoteRenderer,
    type RemoteRenderer,
    type RemoteScreenView,
  } from '../../../lib/services/remote-renderer';
  import type {
    Activity,
    Device,
    RemoteSlotConfig,
    RemoteSlotMap,
  } from '../../../lib/services/types';
  import { OFF_ID } from './binding-source';
  import { activitiesInSlotOrder, devicesInSlotOrder, pushedToRemotes } from './device-order';
  import { hiddenOf } from './remote-lists';
  import { readRemoteSettings } from './remote-config';

  /**
   * The touch remote's screen drawn by the remote's own code (docs/UI_INVENTORY.md 11.3.07),
   * from the page's unsaved map. Nothing is fetched until the user opens it.
   */
  interface Props {
    http: Pick<HubHttpClient, 'get' | 'getBlob' | 'baseUrl'>;
    /** Whether the screen is drawn: the page then shows the view bar. */
    ready: boolean;
    /** The screen picked in the view bar (11.3.10). */
    view: Exclude<RemoteScreenView, 'device'>;
    activities: readonly Activity[];
    /** The app's devices, used when the Hub's own list cannot be read. */
    devices: readonly Device[];
    remoteMap: RemoteSlotMap;
    /** The running activity the screen shows, `-1` for none. */
    activityId: string;
    /** The device the page edits, which the device list opens on. */
    deviceId: string | null;
    config: RemoteSlotConfig;
    autoStart?: boolean;
    previewSlot?: number;
    homeIndex?: number;
    onFooter?: (visible: boolean) => void;
    load?: typeof loadRemoteRenderer;
  }

  let {
    http,
    ready = $bindable(),
    view,
    activities,
    devices,
    remoteMap,
    activityId,
    deviceId,
    config,
    autoStart = false,
    previewSlot,
    homeIndex = 0,
    onFooter,
    load = loadRemoteRenderer,
  }: Props = $props();

  const settings = $derived(readRemoteSettings(config));

  let canvas = $state<HTMLCanvasElement>();
  let renderer = $state<RemoteRenderer | null>(null);
  let unavailable = $state(false);
  /** The devices as the Hub has them: devices.json's order and commands. */
  let pushed = $state<readonly Device[] | null>(null);
  let loadedTheme = $state('classic');
  let slotTheme = $state('');
  let snapshotMissing = $state(false);
  let loading = $state(false);

  $effect(() => {
    if (autoStart && !renderer && !loading && !unavailable) void start();
  });

  async function start(): Promise<void> {
    loading = true;
    const [loaded, list] = await Promise.all([
      load(http.baseUrl),
      http.get<{ devices?: Device[] }>('/api/devices').catch(() => null),
    ]);
    pushed = list?.devices ?? null;
    if (loaded && previewSlot != null && loaded.preview.loadSlotAssets) {
      const slot = await loaded.preview.loadSlotAssets(Number(previewSlot));
      snapshotMissing = !slot;
      if (slot) {
        slotTheme = slot.theme;
        renderer = { preview: loaded.preview, module: slot.module };
      }
    }
    renderer ??= loaded;
    loading = false;
    unavailable = !loaded;
    ready = Boolean(loaded);
  }

  $effect(() => {
    if (!renderer) return;
    const { preview, module } = renderer;
    // Theme packages on the Hub can include names outside the built-in list.
    const name = settings.theme || slotTheme || String(config['theme'] || 'classic');
    if (slotTheme && name === slotTheme) {
      loadedTheme = name;
      return;
    }
    let current = true;
    void preview
      .loadTheme(module, name, (id) => getRemotePluginPackage(http, id))
      .then((ok) => {
        if (current) loadedTheme = ok ? name : 'classic';
      });
    return () => {
      current = false;
    };
  });

  $effect(() => {
    if (!renderer || !canvas) return;
    const { preview, module } = renderer;
    // In this remote's order, and each activity's devices in its card's order, as the Hub pushes
    // them (docs/API.md 7.6 "deviceOrder"), from the page's unsaved map.
    const hiddenDevices = hiddenOf(remoteMap, 'devices');
    const list = devicesInSlotOrder(remoteMap, pushed ?? devices).filter(
      (device) => pushedToRemotes(device) && !hiddenDevices.includes(String(device.id)),
    );
    // A hidden activity still has its own screen while it runs.
    const hiddenActivities = hiddenOf(remoteMap, 'activities').filter(
      (id) => view === 'activities' || id !== activityId,
    );
    preview.writeRemoteConfig(module, {
      activities: activitiesInSlotOrder(remoteMap, activities).filter(
        ({ id }) => !hiddenActivities.includes(String(id)),
      ),
      devices: list,
      remoteMap,
    });
    // The device list opens on the edited device; the remote pushes 16 of them.
    const index = deviceId ? list.slice(0, 16).findIndex((d) => String(d.id) === deviceId) : -1;
    const now = new Date();
    const frame = preview.render(module, canvas, {
      view: view === 'devices' && index >= 0 ? 'device' : view,
      select: view === 'activities' ? homeIndex : Math.max(index, 0),
      active: activityId === OFF_ID ? '' : preview.remoteActivityId(activityId),
      theme: loadedTheme,
      layout: settings.layout,
      gridSize: settings.gridSize,
      tileStyle: settings.tileStyle,
      homeFooter: settings.homeFooter,
      fontSize: settings.fontSize,
      language: settings.language,
      battery: 100,
      minutes: now.getHours() * 60 + now.getMinutes(),
    });
    if (frame?.footerVisible !== undefined) onFooter?.(frame.footerVisible);
  });
</script>

{#if renderer}
  <div class="screen" role="img" aria-label={t('remote_map.preview_label')}>
    {#if previewSlot && (slotTheme || snapshotMissing)}
      <small class="preview-theme">
        {loadedTheme === slotTheme ? slotTheme.replace(/^theme-/, '') : loadedTheme}
      </small>
    {/if}
    <canvas bind:this={canvas} width="240" height="320"></canvas>
  </div>
{:else if unavailable}
  <p class="note">{t('remote_map.preview_unavailable')}</p>
{:else}
  <Button size="small" variant="tonal" {loading} onclick={() => void start()}>
    {t('remote_map.preview_show')}
  </Button>
{/if}

<style>
  .screen {
    position: relative;
  }
  .preview-theme {
    position: absolute;
    bottom: calc(100% + 8px);
    left: 0;
    width: 100%;
    font-size: var(--font-caption);
    text-align: center;
    text-transform: capitalize;
  }
  .screen,
  canvas {
    width: 100%;
    height: 100%;
    image-rendering: auto;
  }

  .note {
    margin: 0;
    padding: var(--space-3);
    color: var(--text-variant);
    font-size: var(--size-caption);
    text-align: center;
  }
</style>
