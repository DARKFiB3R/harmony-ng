<script lang="ts">
  import { tick as settled } from 'svelte';
  import { SvelteMap, SvelteSet } from 'svelte/reactivity';
  import Button from '../../../lib/components/Button.svelte';
  import Dialog from '../../../lib/components/Dialog.svelte';
  import FormSheet from '../../../lib/components/FormSheet.svelte';
  import HubImage from '../../../lib/components/HubImage.svelte';
  import Icon from '../../../lib/components/Icon.svelte';
  import IconPicker, { type IconPickerHttp } from '../../../lib/components/IconPicker.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import Sheet from '../../../lib/components/Sheet.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { appSnackbar, type SnackbarService } from '../../../lib/components/snackbar.svelte.js';
  import { t } from '../../../lib/i18n/index.svelte';
  import { iconFileKey } from '../../../lib/icons/icon-catalog';
  import { storedIconName } from '../../../lib/icons/icon-name.svelte';
  import { deviceIconPaths } from '../../../lib/icons/item-icons';
  import type { Device, RemoteSlotMap } from '../../../lib/services/types';
  import { byteLength } from '../../../lib/util/text';
  import { drawDeviceIcon } from '../../devices/device-icons';
  import { devicesInSlotOrder, pushedToRemotes } from './device-order';
  import {
    GROUP_NAME_BYTES,
    GROUPS_MAX,
    groupsOf,
    hiddenOf,
    withGroup,
    type DeviceGroup,
  } from './remote-lists';

  /**
   * The groups of a touchscreen remote's device list (docs/API.md 7.6, docs/UI_DESIGN.md 7.6): a
   * name, an icon of the Hub's and the devices, Home Assistant's too, that are then below the
   * group's row. They are in the slot's map as edited: the page's Save bar saves it.
   */
  interface Props {
    map: RemoteSlotMap;
    /** The remote's software is too old to show groups. */
    unsupported?: boolean;
    /** Empty until the Hub gave them, and when that failed: the section is not shown then. */
    devices: readonly Device[];
    snackbar?: Pick<SnackbarService, 'show'>;
    /** The Hub of the images and of the icon picker (its lists, uploads); the app's by default. */
    pickerHttp?: IconPickerHttp;
  }

  let {
    map = $bindable(),
    unsupported = false,
    devices,
    snackbar = appSnackbar(),
    pickerHttp,
  }: Props = $props();

  const uid = $props.id();

  const groups = $derived(groupsOf(map));
  const hidden = $derived(hiddenOf(map, 'devices'));
  let editing = $state(false);
  /** The name of the group in the sheet as the map has it; null for a new one. */
  let original = $state<string | null>(null);
  /** Its place in the map as the sheet opened. */
  let place = $state(-1);
  let name = $state('');
  let icon = $state('');
  /** The boxes changed in the sheet: the map may be read again while it is open. */
  const ticks = new SvelteMap<string, boolean>();
  /** The devices of the group as the sheet opened: one hidden on the remote keeps its row. */
  let opened = $state.raw<readonly string[]>([]);
  let tried = $state(false);
  let deleting = $state(false);
  /** The icon sheet, over the group's, and what is picked in it. */
  let picking = $state(false);
  let draft = $state('');
  /** Moves on when the picker closes: an uploaded icon may be another picture at its old address. */
  let revision = $state(Date.now());
  const broken = new SvelteSet<string>();
  let section = $state<HTMLElement>();
  let nameRow = $state<HTMLElement>();
  let iconRow = $state<HTMLElement>();

  const byId = $derived(new Map(devices.map((device) => [device.id, device])));
  const listed = (device: Device) => pushedToRemotes(device) && !hidden.includes(device.id);
  /** A device hidden on the remote has no place in its list, so none to change. */
  const choices = $derived(
    devices.filter((device) => listed(device) || opened.includes(device.id)),
  );

  /**
   * The group in the sheet, by its place while it is still there: the map can hold two of one name
   * (the app makes none), or be read again while the sheet is open. -1 for none.
   */
  function editedAt(): number {
    if (original === null) return -1;
    return groups[place]?.name === original
      ? place
      : groups.findIndex((group) => group.name === original);
  }

  /** The devices of the group with the boxes changed in the sheet. */
  const ticked = $derived.by(() => {
    const now = groups[editedAt()]?.devices ?? [];
    const added = [...ticks].flatMap(([id, on]) => (on && !now.includes(id) ? id : []));
    return [...now.filter((id) => ticks.get(id) !== false), ...added];
  });

  // The map was read again and the group is gone, or has another name: the list shows what is there.
  $effect(() => {
    if (editing && original !== null && editedAt() < 0) editing = picking = deleting = false;
  });

  const nameError = $derived.by(() => {
    const text = name.trim();
    if (!text) return t('device_groups.name_missing');
    if (byteLength(text) > GROUP_NAME_BYTES) return t('device_groups.name_long');
    if (/[<>]/.test(text)) return t('device_groups.name_invalid');
    const at = editedAt();
    const taken = groups.some(
      (group, index) => index !== at && group.name.toLowerCase() === text.toLowerCase(),
    );
    return taken ? t('device_groups.name_taken') : undefined;
  });

  function namesOf(group: DeviceGroup): string {
    return group.devices.flatMap((id) => byId.get(id)?.name ?? []).join(', ');
  }

  /** The remote's device list: Home Assistant's devices are last, but for a place the map gives them. */
  const inOrder = $derived.by(() => {
    const isHa = ({ type }: Device) => type === 'HomeAssistant';
    const shown = devices.filter(listed);
    const pushed = [...shown.filter((device) => !isHa(device)), ...shown.filter(isHa)];
    return devicesInSlotOrder(map, pushed);
  });

  /** Whose icon the remote draws without a chosen one. */
  const firstOf = (ids: readonly string[]) => inOrder.find(({ id }) => ids.includes(id));

  /** The other group a device is in now: it leaves that one when it is ticked. */
  function otherGroup(id: string): string | undefined {
    const at = editedAt();
    return groups.find((group, index) => index !== at && group.devices.includes(id))?.name;
  }

  function edit(group: DeviceGroup | null, at = -1): void {
    place = at;
    original = group?.name ?? null;
    name = group?.name ?? '';
    icon = group?.icon ?? '';
    opened = group?.devices ?? [];
    ticks.clear();
    tried = false;
    editing = true;
  }

  function submit(): void {
    tried = true;
    if (nameError) {
      // The name is above a list that can be long; its error is the field's description.
      nameRow?.querySelector('input')?.focus();
      return;
    }
    if (original === null && groups.length >= GROUPS_MAX) return;
    const known = devices.map(({ id }) => id).filter((id) => ticked.includes(id));
    map = withGroup(map, editedAt(), {
      name: name.trim(),
      ...(icon && { icon }),
      devices: [...known, ...ticked.filter((id) => !byId.has(id))],
    });
    editing = false;
  }

  async function remove(): Promise<void> {
    map = withGroup(map, editedAt(), null);
    deleting = editing = false;
    // The focus was to go back to the group's row, which is gone.
    await settled();
    if (document.activeElement === document.body)
      [...(section?.querySelectorAll('button') ?? [])].at(-1)?.focus();
  }

  async function closePicker(): Promise<void> {
    picking = false;
    revision = Date.now();
    // The sheet under it opens on its first field.
    await settled();
    iconRow?.querySelector('button')?.focus();
  }

  function useDraft(): void {
    icon = draft;
    void closePicker();
  }

  function forgetDeleted(file: string): void {
    const deleted = iconFileKey(file);
    if (iconFileKey(draft) === deleted) draft = '';
    if (iconFileKey(icon) === deleted) icon = '';
  }
</script>

<!-- The icon chosen, else the one the remote draws: the first device's. -->
{#snippet picture(file: string | undefined, first: Device | undefined)}
  {@const src = file ? `/assets/icons/${encodeURIComponent(file)}?v=${revision}` : ''}
  <span class="frame" class:drawn={!src || broken.has(src)} aria-hidden="true">
    {#if src && !broken.has(src)}
      <HubImage {src} alt="" size={28} http={pickerHttp} onerror={() => broken.add(src)} />
    {:else}
      <Icon paths={first ? deviceIconPaths(first) : drawDeviceIcon(file ?? '')} />
    {/if}
  </span>
{/snippet}

{#if devices.length || editing}
  <section class="device-groups" bind:this={section}>
    <SectionLabel label={t('device_groups.title')} id="rs-device-groups" />
    <p class="hint">{t('device_groups.hint')}</p>
    {#if unsupported}<p class="hint">{t('device_groups.unsupported')}</p>{/if}
    <ListGroup labelledby="rs-device-groups">
      {#each groups as group, at (at)}
        <ListRow
          title={group.name}
          subtitle={namesOf(group) || t('device_groups.empty')}
          chevron
          onclick={() => edit(group, at)}
        >
          {#snippet leading()}{@render picture(group.icon, firstOf(group.devices))}{/snippet}
        </ListRow>
      {/each}
      <ListRow
        title={t('device_groups.add')}
        subtitle={groups.length >= GROUPS_MAX
          ? t('device_groups.full', { max: GROUPS_MAX })
          : undefined}
        disabled={groups.length >= GROUPS_MAX}
        chevron
        onclick={() => edit(null)}
      />
    </ListGroup>
  </section>

  <FormSheet
    open={editing && !picking}
    title={original ?? t('device_groups.add')}
    closeLabel={t('actions.close')}
    submitLabel={t('actions.save')}
    onsubmit={submit}
    onclose={() => (editing = false)}
  >
    <div bind:this={nameRow}>
      <TextField
        label={t('device_groups.name')}
        bind:value={name}
        error={tried ? nameError : undefined}
        autocomplete="off"
      />
    </div>
    <div bind:this={iconRow}>
      <ListGroup label={t('device_groups.icon')}>
        <ListRow
          title={t('device_groups.icon')}
          subtitle={icon ? storedIconName(icon) : t('device_groups.icon_first')}
          chevron
          onclick={() => {
            draft = icon;
            picking = true;
          }}
        >
          {#snippet leading()}
            {@render picture(icon, firstOf(ticked))}
          {/snippet}
        </ListRow>
      </ListGroup>
    </div>
    <fieldset>
      <legend>{t('device_groups.devices')}</legend>
      <ul class="choices">
        {#each choices as device (device.id)}
          {@const other = otherGroup(device.id)}
          {@const whyId = other ? `${uid}-in-${device.id}` : undefined}
          <li>
            <label>
              <input
                type="checkbox"
                checked={ticked.includes(device.id)}
                aria-describedby={whyId}
                onchange={(event) => ticks.set(device.id, event.currentTarget.checked)}
              />
              <span>{device.name}</span>
            </label>
            {#if other}
              <p class="why" id={whyId}>{t('device_groups.in_other', { name: other })}</p>
            {/if}
          </li>
        {/each}
      </ul>
    </fieldset>
    {#snippet actions()}
      {#if original !== null}
        <Button variant="text" onclick={() => (deleting = true)}>
          {t('actions.delete')}
        </Button>
      {/if}
    {/snippet}
  </FormSheet>

  <Sheet
    open={editing && picking}
    title={t('device_groups.icon')}
    closeLabel={t('actions.close')}
    onclose={() => void closePicker()}
  >
    <div class="picking">
      <IconPicker
        label={t('device_groups.icon')}
        choices={[]}
        choicesCategory="devices"
        value={draft}
        draw={drawDeviceIcon}
        http={pickerHttp}
        {snackbar}
        onchange={(file) => (draft = file)}
        ondeleted={forgetDeleted}
      />
      <!-- The arrow keys pick as they move through the icons: only these buttons choose. -->
      <div class="use">
        {#if icon}
          <Button
            variant="text"
            onclick={() => {
              draft = '';
              useDraft();
            }}
          >
            {t('device_groups.icon_first')}
          </Button>
        {/if}
        <Button disabled={!draft} onclick={useDraft}>{t('device_groups.use')}</Button>
      </div>
    </div>
  </Sheet>

  <Dialog
    open={deleting}
    destructive
    title={t('device_groups.delete_title', { name: original ?? '' })}
    message={t('device_groups.delete_message')}
    confirmLabel={t('actions.delete')}
    cancelLabel={t('actions.cancel')}
    onconfirm={() => void remove()}
    oncancel={() => (deleting = false)}
  />
{/if}

<style>
  .hint {
    margin: 0 0 var(--space-2);
    color: var(--text-variant);
    font-size: var(--size-caption);
  }

  .frame {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    inline-size: 32px;
    block-size: 32px;
    border-radius: 6px;
    background: #1c2026;
  }

  /* A drawing has the row's own colour. */
  .frame.drawn {
    background: none;
  }

  fieldset {
    min-inline-size: 0;
    margin: 0;
    padding: 0;
    border: 0;
  }

  legend {
    padding: 0;
    color: var(--text-variant);
    font-size: var(--size-label);
  }

  /* The sheet cuts what sticks out of it: room for the first row's focus ring. */
  .choices {
    margin: 0;
    padding: var(--space-1);
    list-style: none;
  }

  .choices li:not(:first-child) {
    border-top: 1px solid var(--divider);
  }

  /* Under the name, past the checkbox. */
  .why {
    margin: calc(-1 * var(--space-2)) 0 var(--space-2) calc(20px + var(--space-3));
    color: var(--text-variant);
    font-size: var(--size-subtitle);
  }

  label {
    display: flex;
    align-items: center;
    gap: var(--space-3);
    min-height: var(--touch-min);
    color: var(--text);
    cursor: pointer;
  }

  input[type='checkbox'] {
    flex: none;
    width: 20px;
    height: 20px;
    margin: 0;
    accent-color: var(--primary);
  }

  label:focus-within {
    box-shadow: var(--focus-ring);
  }

  /* Always in view under the icons, over the sheet's own space at the bottom (HaIconsSection). */
  .use {
    --sheet-end: calc(var(--space-5) + env(safe-area-inset-bottom, 0px));

    position: sticky;
    bottom: calc(-1 * var(--sheet-end));
    z-index: 1;
    display: grid;
    gap: var(--space-2);
    margin-block-end: calc(-1 * var(--sheet-end));
    padding-block: var(--space-3) var(--sheet-end);
    background: var(--card);
  }

  /* An icon the keyboard reaches scrolls clear of the buttons. */
  .picking :global(input[type='radio']) {
    scroll-margin-block: calc(2 * var(--touch-min) + 2 * var(--space-3) + 80px);
  }
</style>
