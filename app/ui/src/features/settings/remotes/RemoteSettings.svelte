<script lang="ts">
  import Dialog from '../../../lib/components/Dialog.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import RadioGroup, { type RadioOption } from '../../../lib/components/RadioGroup.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import Sheet from '../../../lib/components/Sheet.svelte';
  import Stepper from '../../../lib/components/Stepper.svelte';
  import SwitchRow from '../../../lib/components/SwitchRow.svelte';
  import { LOCALES, t, type MessageKey } from '../../../lib/i18n/index.svelte';
  import type { SnackbarService } from '../../../lib/components/snackbar.svelte.js';
  import type { HubHttpClient } from '../../../lib/services/http';
  import type {
    Activity,
    Device,
    RemoteSlotConfig,
    RemoteSlotMap,
    RfSlot,
  } from '../../../lib/services/types';
  import type { loadRemoteRenderer } from '../../../lib/services/remote-renderer';
  import {
    FONT_SIZES,
    HOME_LAYOUTS,
    REMOTE_LANGUAGES,
    REMOTE_THEMES,
    SCREEN_TIMEOUTS,
    type ButtonBacklight,
    type RemoteSettings,
    type TouchSensitivity,
  } from './remote-config';
  import DeviceGroupsSection from './DeviceGroupsSection.svelte';
  import { startableActivities } from './button-map';
  import ScreenPreview from './ScreenPreview.svelte';
  import HaIconsSection from './HaIconsSection.svelte';
  import HiddenSection from './HiddenSection.svelte';
  import HoldBehaviorCard from './HoldBehaviorCard.svelte';

  /**
   * The settings of a touchscreen remote (docs/UI_DESIGN.md 7.6), a section of the remotes' page,
   * which reads them, compares them with the Hub's and saves them.
   */
  interface Props {
    remote: RfSlot;
    edited: RemoteSettings;
    config: RemoteSlotConfig;
    /** The map the home preview draws from; unlike `map`, also on a Hub without the lists. */
    remoteMap: RemoteSlotMap | null;
    loadRenderer?: typeof loadRemoteRenderer;
    /** Off while saving: the save reads the stored file again, which would replace new edits. */
    disabled: boolean;
    /**
     * The slot's button map as edited, for the remote's device groups and what it does not list;
     * null on a Hub without them.
     */
    map: RemoteSlotMap | null;
    activities: readonly Activity[];
    /** Also for the Home Assistant icons, which every remote shares: read and saved on their own. */
    devices: readonly Device[];
    http: Pick<HubHttpClient, 'get' | 'getBlob' | 'post' | 'baseUrl'>;
    snackbar: Pick<SnackbarService, 'show'>;
  }

  let {
    remote,
    edited = $bindable(),
    config,
    remoteMap,
    loadRenderer,
    disabled,
    map = $bindable(),
    activities,
    devices,
    http,
    snackbar,
  }: Props = $props();

  /** The two questions before headless mode: 1, then 2. */
  let headlessStep = $state(0);
  let previewFooter = $state(false);
  const grids = [
    [1, 2],
    [1, 3],
    [2, 3],
    [3, 5],
    [1, 1],
    [2, 2],
    [2, 4],
    [1, 4],
    [1, 5],
    [2, 1],
    [2, 5],
    [3, 1],
    [3, 2],
    [3, 3],
    [3, 4],
  ] as const;
  const homeActivities = $derived(startableActivities(activities));
  const dimensions = $derived(grids[edited.gridSize - 1] ?? [2, 3]);
  const capacity = $derived(dimensions[0] * dimensions[1]);

  function resizeGrid(columns: number, rows: number) {
    const index = grids.findIndex(([w, h]) => w === columns && h === rows);
    if (index < 0) return;
    edited.gridSize = index + 1;
    previewPage = 1;
  }

  const pages = $derived(Math.max(1, Math.ceil(homeActivities.length / capacity)));
  let previewPage = $state(1);
  type ChoiceName =
    | 'language'
    | 'timeout'
    | 'btnBacklight'
    | 'nightStart'
    | 'nightEnd'
    | 'theme'
    | 'layout'
    | 'homeFooter'
    | 'touchSensitivity';
  let choosing = $state<ChoiceName | null>(null);

  function setHeadless(on: boolean): void {
    if (!on) return;
    // Off until both questions are answered.
    edited.noScreen = false;
    headlessStep = 1;
  }

  const BACKLIGHT: Record<ButtonBacklight, MessageKey> = {
    0: 'remote_settings.backlight_off',
    1: 'remote_settings.backlight_awake',
    2: 'remote_settings.backlight_night',
  };
  const SENSITIVITY: Record<TouchSensitivity, MessageKey> = {
    1: 'remote_settings.sensitivity_low',
    2: 'remote_settings.sensitivity_normal',
    3: 'remote_settings.sensitivity_high',
  };
  const HOURS = Array.from({ length: 24 }, (_, hour) => hour);

  const labelled = <T extends string | number>(
    values: readonly T[],
    label: (value: T) => string,
  ): RadioOption[] => values.map((value) => ({ value, label: label(value) }));
  const hour = (value: number) => `${String(value).padStart(2, '0')}:00`;

  const packageHint = $derived<MessageKey>(
    (remote.theme_api ?? 0) > 0
      ? 'remote_settings.theme_package'
      : 'remote_settings.theme_package_old',
  );
  const choices = $derived.by((): Record<ChoiceName, { title: string; options: RadioOption[] }> => {
    // A timeout another client stored stays one of the choices.
    const timeouts = [...new Set([...SCREEN_TIMEOUTS, edited.timeout])].sort((a, b) => a - b);
    const REMOTE_LANGUAGE_NAMES: Record<string, string> = { he: 'עברית' };
    const language = (code: string) =>
      LOCALES.find((locale) => locale.code === code)?.name ?? REMOTE_LANGUAGE_NAMES[code] ?? code;
    return {
      language: {
        title: t('remote_settings.language'),
        options: labelled(REMOTE_LANGUAGES, language),
      },
      timeout: {
        title: t('remote_settings.timeout'),
        options: labelled(timeouts, (count) => t('remote_settings.seconds', { count })),
      },
      btnBacklight: {
        title: t('remote_settings.backlight'),
        options: labelled([0, 1, 2] as const, (value) => t(BACKLIGHT[value])),
      },
      nightStart: { title: t('remote_settings.night_start'), options: labelled(HOURS, hour) },
      nightEnd: { title: t('remote_settings.night_end'), options: labelled(HOURS, hour) },
      theme: {
        title: t('remote_settings.theme'),
        // Dark and Light come from the remote plugin catalog: a remote without them keeps its theme.
        // One that takes no packages (theme_api 0) has them only from an older update
        options: labelled(REMOTE_THEMES, (theme) => t(`remote_settings.theme_${theme}`)).map(
          (option) =>
            option.value === 'dark' || option.value === 'light'
              ? { ...option, description: t(packageHint) }
              : option,
        ),
      },
      layout: {
        title: t('remote_settings.layout'),
        options: labelled(HOME_LAYOUTS, (layout) => t(`remote_settings.layout_${layout}`)),
      },
      homeFooter: {
        title: t('remote_settings.show_footer'),
        options: labelled([0, 1, 2] as const, (v) =>
          t(
            (
              [
                'remote_settings.layout_theme',
                'remote_settings.footer_on',
                'remote_settings.footer_off',
              ] as const
            )[v],
          ),
        ),
      },
      touchSensitivity: {
        title: t('remote_settings.sensitivity'),
        options: labelled([1, 2, 3] as const, (value) => t(SENSITIVITY[value])),
      },
    };
  });

  const shown = (name: ChoiceName) => edited[name];
  function choiceLabel(name: ChoiceName): string {
    const value = shown(name);
    if (name === 'theme' && value === '') return t('remote_settings.theme_on_remote');
    return choices[name].options.find((option) => option.value === value)?.label ?? '';
  }

  function choose(value: string | number): void {
    // The value is one of the options built above for this setting.
    if (choosing) edited[choosing] = value as never;
    choosing = null;
  }
</script>

{#snippet tileControl(
  key: 'icon_size' | 'icon_position' | 'text_position',
  shift: number,
  axis = '',
)}
  {@const label = t(`remote_settings.${key}`)}
  {@const minus = !axis ? '−' : axis === 'X' ? '←' : '↑'}
  {@const plus = !axis ? '+' : axis === 'X' ? '→' : '↓'}
  {@const fineShift = shift === 3 ? 16 : shift === 6 ? 19 : shift === 9 ? 22 : 24}
  {@const level = edited.tileStyle & 0x8000 ? (edited.tileStyle >> shift) & 7 : 0}
  {@const steps = !axis ? 1 : shift < 9 ? 8 : 4}
  {@const start = 0}
  {@const min = axis ? -3 * steps : -3}
  {@const max = axis ? 3 * steps : 6}
  {@const value = !level
    ? start
    : !axis
      ? level - 4 + ((edited.tileStyle >> 29) & 3)
      : (level - 4) * steps + ((edited.tileStyle >> fineShift) & (steps - 1))}
  {@const adjust = (step: number) => {
    const next = value + step;
    const previous = edited.tileStyle & 0x8000 ? edited.tileStyle : 0;
    const code = Math.min(7, 4 + Math.floor(next / steps));
    let style = (previous & ~(7 << shift)) | (code << shift) | 0x8000;
    if (axis) style = (style & ~((steps - 1) << fineShift)) | ((next & (steps - 1)) << fineShift);
    else style = (style & ~(3 << 29)) | (Math.max(0, next - 3) << 29);
    edited.tileStyle = style;
  }}
  <div class="type-size" role="group" aria-label={label}>
    <span>{label}</span>
    <div>
      <button
        type="button"
        disabled={value <= min}
        aria-label={label + ' ' + minus}
        onclick={() => adjust(-1)}
      >
        {minus}
      </button>
      <output>
        {!level
          ? t('remote_settings.tile_auto')
          : shift === 0
            ? 70 + 10 * value + '%'
            : value > 0
              ? '+' + value
              : value}
      </output>
      <button
        type="button"
        disabled={value >= max}
        aria-label={label + ' ' + plus}
        onclick={() => adjust(1)}
      >
        {plus}
      </button>
    </div>
  </div>
{/snippet}

{#snippet textSize()}
  {@const grid = edited.layout === 'grid'}
  {@const extra = grid ? (edited.tileStyle >> 26) & 7 : 0}
  {@const level = FONT_SIZES.indexOf(edited.fontSize) + extra}
  {@const adjustText = (step: number) => {
    const next = level + step;
    const last = FONT_SIZES.length - 1;
    edited.fontSize = FONT_SIZES[Math.min(last, next)] ?? edited.fontSize;
    if (grid) {
      const style = edited.tileStyle & 0x8000 ? edited.tileStyle : 0;
      edited.tileStyle =
        (style & ~(7 << 26)) | (Math.max(0, next - last) << 26) | (next > last ? 0x8000 : 0);
    }
  }}
  <div class="type-size" role="group" aria-label={t('remote_settings.font_size')}>
    <span>{t('remote_settings.font_size')}</span>
    <div>
      <button
        type="button"
        disabled={level === 0}
        aria-label={t('remote_settings.font_size') + ' −'}
        onclick={() => adjustText(-1)}
      >
        −
      </button>
      <output>
        {extra ? 'XL +' + extra * 2 + ' px' : t(`remote_settings.font_${edited.fontSize}`)}
      </output>
      <button
        type="button"
        disabled={level === FONT_SIZES.length - 1 + (grid ? 7 : 0)}
        aria-label={t('remote_settings.font_size') + ' +'}
        onclick={() => adjustText(1)}
      >
        +
      </button>
    </div>
  </div>
{/snippet}

{#snippet choice(name: ChoiceName)}
  <ListRow
    title={choices[name].title}
    value={choiceLabel(name)}
    chevron
    onclick={() => (choosing = name)}
  />
{/snippet}

<fieldset {disabled}>
  {#if (remote.theme_api ?? 0) > 0}
    <section class="group">
      <ListGroup label={t('remote_plugins.title')}>
        <ListRow
          title={t('remote_plugins.title')}
          subtitle={t('remote_plugins.row_detail')}
          href={`#/settings/remotes/${remote.slot}/plugins`}
          chevron
        />
      </ListGroup>
    </section>
  {/if}
  <section class="group">
    <SectionLabel label={t('remote_settings.activities')} id="rs-activities" />
    <ListGroup labelledby="rs-activities">
      {@render choice('language')}
      <li>
        <SwitchRow
          label={t('remote_settings.confirm_activity')}
          description={t('remote_settings.confirm_activity_detail')}
          bind:checked={edited.confirmActivity}
        />
      </li>
      <li>
        <SwitchRow
          label={t('remote_settings.numpad')}
          description={t('remote_settings.numpad_detail')}
          bind:checked={edited.numpadEnabled}
        />
      </li>
      <li>
        <SwitchRow
          label={t('remote_settings.headless')}
          description={t('remote_settings.headless_detail')}
          bind:checked={edited.noScreen}
          onchange={setHeadless}
        />
      </li>
    </ListGroup>
  </section>

  <section class="group">
    <SectionLabel label={t('remote_settings.display')} id="rs-display" />
    <ListGroup labelledby="rs-display">
      <li class="field">
        <Stepper
          label={t('remote_settings.brightness')}
          decrementLabel={t('remote_settings.brightness_less')}
          incrementLabel={t('remote_settings.brightness_more')}
          min={1}
          max={5}
          bind:value={edited.brightness}
        />
      </li>
      {@render choice('timeout')}
      {@render choice('btnBacklight')}
      <li class="field">
        <Stepper
          label={t('remote_settings.backlight_level')}
          decrementLabel={t('remote_settings.backlight_level_less')}
          incrementLabel={t('remote_settings.backlight_level_more')}
          min={1}
          max={5}
          bind:value={edited.btnBacklightLevel}
        />
      </li>
      {@render choice('nightStart')}
      {@render choice('nightEnd')}
      {@render choice('theme')}
      {@render choice('layout')}
      {#if edited.layout === 'grid'}
        <li class="tiles">
          <fieldset>
            <legend>
              {t('remote_settings.grid_size')} <span>{dimensions[0]} × {dimensions[1]}</span>
            </legend>
            <div class="dimensions">
              <Stepper
                label={t('remote_settings.columns')}
                value={dimensions[0]}
                min={1}
                max={3}
                onchange={(value) => resizeGrid(value, dimensions[1])}
              />
              <Stepper
                label={t('remote_settings.rows')}
                value={dimensions[1]}
                min={1}
                max={5}
                onchange={(value) => resizeGrid(dimensions[0], value)}
              />
            </div>
            {@render tileControl('icon_size', 0)}
            <div class="axis-pair">
              {@render tileControl('icon_position', 3, 'X')}
              {@render tileControl('icon_position', 6, 'Y')}
            </div>
            {@render textSize()}
            <div class="axis-pair">
              {@render tileControl('text_position', 9, 'X')}
              {@render tileControl('text_position', 12, 'Y')}
            </div>
            <SwitchRow
              label={t('remote_settings.show_footer')}
              checked={edited.homeFooter === 1 || (edited.homeFooter === 0 && previewFooter)}
              onchange={(on) => (edited.homeFooter = on ? 1 : 2)}
            />
            <button
              type="button"
              class="default-grid"
              disabled={!edited.gridSize && !edited.homeFooter && !edited.tileStyle}
              onclick={() => {
                edited.tileStyle = 0;
                edited.gridSize = 0;
                edited.homeFooter = 0;
                previewPage = 1;
              }}
            >
              {t('remote_settings.layout_theme')}
            </button>
          </fieldset>
          {#if remoteMap}
            <div class="preview-column">
              <div class="handset">
                <ScreenPreview
                  {http}
                  ready={false}
                  view="activities"
                  activities={homeActivities}
                  homeIndex={(Math.min(previewPage, pages) - 1) * capacity}
                  {devices}
                  {remoteMap}
                  activityId="-1"
                  deviceId={null}
                  config={{
                    ...config,
                    gridSize: edited.gridSize,
                    tileStyle: edited.tileStyle,
                    homeFooter: edited.homeFooter,
                    fontSize: edited.fontSize,
                    layout: edited.layout,
                  }}
                  load={loadRenderer}
                  previewSlot={remote.slot}
                  autoStart
                  onFooter={(visible) => (previewFooter = visible)}
                />
              </div>
              {#if pages > 1}
                {@const page = Math.min(previewPage, pages)}
                <div class="pager">
                  <button
                    type="button"
                    disabled={page === 1}
                    aria-label={t('remote_map.preview_label') + ' −'}
                    onclick={() => (previewPage = page - 1)}
                  >
                    ‹
                  </button>
                  <output>{page} / {pages}</output>
                  <button
                    type="button"
                    disabled={page === pages}
                    aria-label={t('remote_map.preview_label') + ' +'}
                    onclick={() => (previewPage = page + 1)}
                  >
                    ›
                  </button>
                </div>
              {/if}
            </div>
          {/if}
        </li>
      {/if}
      {#if edited.layout !== 'grid'}
        {@render choice('homeFooter')}
        <li class="field">{@render textSize()}</li>
      {/if}
    </ListGroup>
  </section>

  {#if map}
    <HiddenSection bind:map {devices} {activities} />
    <DeviceGroupsSection
      bind:map
      unsupported={remote.device_groups === false}
      {devices}
      {snackbar}
    />
  {/if}
  <HaIconsSection {devices} {http} {snackbar} />

  <section class="group">
    <SectionLabel label={t('remote_settings.touch')} id="rs-touch" />
    <ListGroup labelledby="rs-touch">
      <li>
        <SwitchRow
          label={t('remote_settings.touchscreen')}
          description={t('remote_settings.touchscreen_detail')}
          bind:checked={edited.touchEnabled}
        />
      </li>
      <li>
        <SwitchRow
          label={t('remote_settings.cap_buttons')}
          description={t('remote_settings.cap_buttons_detail')}
          bind:checked={edited.capButtonsEnabled}
        />
      </li>
      {@render choice('touchSensitivity')}
    </ListGroup>
  </section>

  <section class="group">
    <SectionLabel label={t('remotes.input_settings')} id="rs-keys" />

    <ListGroup labelledby="rs-keys">
      <li>
        <SwitchRow
          label={t('remotes.key_ack_label')}
          description={t('remotes.key_ack_desc')}
          bind:checked={edited.keyAckEnabled}
        />
      </li>

      <li class="field">
        <HoldBehaviorCard
          bind:longPressMs={edited.longPressMs}
          bind:doublePressMs={edited.doublePressMs}
        />
      </li>
    </ListGroup>
  </section>

  <section class="group">
    <SectionLabel label={t('remote_settings.power')} id="rs-power" />
    <ListGroup labelledby="rs-power">
      <li>
        <SwitchRow
          label={t('remote_settings.gyro')}
          description={t('remote_settings.gyro_detail')}
          bind:checked={edited.gyroEnabled}
        />
      </li>
    </ListGroup>
  </section>

  <section class="group">
    <SectionLabel label={t('remote_settings.system')} id="rs-system" />
    <ListGroup labelledby="rs-system">
      <li>
        <SwitchRow
          label={t('remote_settings.debug')}
          description={t('remote_settings.debug_detail')}
          bind:checked={edited.debugLogging}
        />
      </li>
    </ListGroup>
  </section>
</fieldset>

{#if choosing}
  <Sheet
    open
    title={choices[choosing].title}
    closeLabel={t('actions.close')}
    onclose={() => (choosing = null)}
  >
    <RadioGroup
      label={choices[choosing].title}
      options={choices[choosing].options}
      value={edited[choosing]}
      onchange={choose}
    />
  </Sheet>
{/if}

<Dialog
  open={headlessStep === 1}
  destructive
  title={t('remote_settings.headless_title')}
  message={t('remote_settings.headless_message')}
  confirmLabel={t('remote_settings.headless_continue')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => (headlessStep = 2)}
  oncancel={() => (headlessStep = 0)}
/>
<Dialog
  open={headlessStep === 2}
  destructive
  title={t('remote_settings.headless_confirm_title')}
  message={t('remote_settings.headless_confirm_message')}
  confirmLabel={t('remote_settings.headless_confirm')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => {
    headlessStep = 0;
    edited.noScreen = true;
  }}
  oncancel={() => (headlessStep = 0)}
/>

<style>
  .tiles {
    display: flex;
    flex-wrap: wrap;
    gap: var(--space-4);
    align-items: center;
    justify-content: center;
    padding: var(--space-4);
  }
  .tiles fieldset {
    flex: 1 1 310px;
  }
  .tiles legend {
    width: 100%;
    font-weight: 600;
    margin-bottom: 12px;
  }
  .tiles legend span {
    float: right;
    color: var(--primary);
  }
  .tiles fieldset {
    display: grid;
    gap: 8px;
    container-type: inline-size;
  }
  .axis-pair + .type-size {
    border-top: 1px solid var(--outline);
    padding-top: 8px;
  }
  .axis-pair {
    display: grid;
    gap: 6px;
  }
  @container (min-width: 320px) {
    .axis-pair {
      grid-template-columns: repeat(2, minmax(0, 1fr));
    }
    .axis-pair .type-size {
      display: grid;
      gap: 4px;
      grid-template-columns: 1fr;
    }
    .tiles .axis-pair .type-size > div {
      width: 100%;
    }
  }
  .tiles .type-size button,
  .dimensions :global(.controls button),
  .dimensions :global(.controls input) {
    height: 36px;
  }
  .tiles .type-size button {
    width: 36px;
  }
  .tiles .type-size > div {
    width: min(100%, 144px);
  }
  .tiles .type-size output {
    white-space: nowrap;
  }
  .dimensions {
    display: grid;
    gap: 6px;
  }
  .dimensions :global(.stepper) {
    flex-direction: row;
    align-items: center;
    flex-wrap: wrap;
    justify-content: space-between;
  }
  .dimensions :global(.controls) {
    align-self: center;
  }
  .dimensions :global(.label) {
    font-size: inherit;
  }
  .dimensions :global(.controls),
  .type-size > div {
    width: min(100%, 152px);
    justify-content: space-between;
    border-radius: var(--radius-key);
  }
  .preview-column {
    display: grid;
    justify-items: center;
    grid-template-columns: minmax(0, 1fr);
    gap: 12px;
    width: min(100%, 252px);
    padding-top: 24px;
  }
  .pager {
    display: flex;
    align-items: center;
    gap: 12px;
  }
  .pager button {
    font-size: 24px;
    border: 1px solid var(--outline);
    border-radius: 50%;
    color: inherit;
    background: transparent;
    width: var(--touch-min);
    height: var(--touch-min);
    cursor: pointer;
  }
  .pager button:disabled,
  .default-grid:disabled {
    opacity: 0.4;
    cursor: default;
  }
  .pager output {
    min-width: 6ch;
    text-align: center;
  }
  .type-size,
  .type-size > div {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }
  .type-size > div {
    border-radius: var(--radius-key);
    border: 1px solid var(--outline);
  }
  .type-size > div {
    gap: 0;
    flex-wrap: nowrap;
  }
  .type-size button {
    font: inherit;
    font-size: 22px;
    width: var(--touch-min);
    height: var(--touch-min);
    background: transparent;
    color: inherit;
    border: 0;
    cursor: pointer;
  }
  .type-size button:disabled {
    opacity: 0.35;
    cursor: default;
  }
  .type-size output {
    flex: 1;
    white-space: nowrap;
    min-width: 0;
    font-size: var(--size-label);
    text-align: center;
  }
  .tiles fieldset > button {
    display: grid;
    place-items: center;
    gap: 6px;
    border-radius: var(--radius-key);
    padding: 10px;
    color: inherit;
    border: 1px solid var(--outline);
    background: transparent;
    cursor: pointer;
    font: inherit;
  }
  .default-grid {
    width: 100%;
    margin-top: 8px;
  }
  .handset {
    width: min(240px, calc(100% - 12px));
    aspect-ratio: 3/4;
    outline: 6px solid var(--canvas);
    border-radius: var(--radius-key);
    margin: 6px;
  }

  fieldset {
    min-inline-size: 0;
    margin: 0;
    padding: 0;
    border: 0;
  }

  /* HiddenSection, DeviceGroupsSection and HaIconsSection are components of their own: their
     sections are out of this style's scope. */
  .group + .group,
  .group + :global(.remote-hidden),
  :global(.remote-hidden) + .group,
  :global(.remote-hidden + .device-groups),
  :global(.remote-hidden + .ha-icons),
  .group + :global(.device-groups),
  :global(.device-groups) + .group,
  :global(.device-groups + .ha-icons),
  .group + :global(.ha-icons),
  :global(.ha-icons) + .group {
    margin-top: var(--space-5);
  }

  /* A control in a list group, with the hairline a list row has above it. */
  li {
    list-style: none;
  }

  li:not(:first-child) {
    border-top: 1px solid var(--divider);
  }

  .field {
    padding: var(--space-2) var(--space-4);
  }
</style>
