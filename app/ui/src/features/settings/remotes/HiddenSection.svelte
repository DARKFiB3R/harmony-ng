<script lang="ts">
  import { SvelteMap } from 'svelte/reactivity';
  import FormSheet from '../../../lib/components/FormSheet.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import { t } from '../../../lib/i18n/index.svelte';
  import type { Activity, Device, RemoteSlotMap } from '../../../lib/services/types';
  import { startableActivities } from './button-map';
  import { pushedToRemotes } from './device-order';
  import { hiddenOf, withTicks, type HiddenKind } from './remote-lists';

  /**
   * The devices and activities a touchscreen remote does not list (docs/API.md 7.6,
   * docs/UI_DESIGN.md 7.6), in the slot's map as edited: the page's Save bar saves it.
   */
  interface Props {
    map: RemoteSlotMap;
    devices: readonly Device[];
    activities: readonly Activity[];
  }

  let { map = $bindable(), devices, activities }: Props = $props();

  const KINDS: readonly HiddenKind[] = ['devices', 'activities'];

  let kind = $state<HiddenKind>('devices');
  let editing = $state(false);
  /** The boxes changed in the sheet: the map may be read again while it is open. */
  const ticks = new SvelteMap<string, boolean>();

  interface Item {
    readonly id: string;
    readonly name: string;
  }
  const item = ({ id, name }: Device | Activity): Item => ({ id: String(id), name });
  /** A device no remote is pushed is in no list this could change. */
  const items = $derived<Record<HiddenKind, Item[]>>({
    devices: devices.filter(pushedToRemotes).map(item),
    activities: startableActivities(activities).map(item),
  });

  function namesOf(each: HiddenKind): string {
    const hidden = hiddenOf(map, each);
    return items[each].flatMap(({ id, name }) => (hidden.includes(id) ? name : [])).join(', ');
  }

  function edit(which: HiddenKind): void {
    kind = which;
    ticks.clear();
    editing = true;
  }

  function submit(): void {
    map = withTicks(map, kind, ticks);
    editing = false;
  }
</script>

{#if editing || KINDS.some((each) => items[each].length)}
  <section class="remote-hidden">
    <SectionLabel label={t('remote_hidden.title')} id="rs-remote-hidden" />
    <p class="hint">{t('remote_hidden.hint')}</p>
    <ListGroup labelledby="rs-remote-hidden">
      {#each KINDS as each (each)}
        {#if items[each].length}
          <ListRow
            title={t(`remote_hidden.${each}`)}
            subtitle={namesOf(each) || t('remote_hidden.none')}
            chevron
            onclick={() => edit(each)}
          />
        {/if}
      {/each}
    </ListGroup>
  </section>

  <FormSheet
    open={editing}
    title={t(`remote_hidden.${kind}`)}
    closeLabel={t('actions.close')}
    message={t('remote_hidden.message')}
    submitLabel={t('actions.save')}
    onsubmit={submit}
    onclose={() => (editing = false)}
  >
    <ul class="choices">
      {#each items[kind] as { id, name } (id)}
        <li>
          <label>
            <input
              type="checkbox"
              checked={ticks.get(id) ?? hiddenOf(map, kind).includes(id)}
              onchange={(event) => ticks.set(id, event.currentTarget.checked)}
            />
            <span>{name}</span>
          </label>
        </li>
      {/each}
    </ul>
  </FormSheet>
{/if}

<style>
  .hint {
    margin: 0 0 var(--space-2);
    color: var(--text-variant);
    font-size: var(--size-caption);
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
</style>
