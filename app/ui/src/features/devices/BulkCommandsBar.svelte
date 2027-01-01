<script lang="ts">
  import Button from '../../lib/components/Button.svelte';
  import Dialog from '../../lib/components/Dialog.svelte';
  import RadioGroup from '../../lib/components/RadioGroup.svelte';
  import Stepper from '../../lib/components/Stepper.svelte';
  import SwitchRow from '../../lib/components/SwitchRow.svelte';
  import { appSnackbar } from '../../lib/components/snackbar.svelte.js';
  import { formatList, t } from '../../lib/i18n/index.svelte';
  import { getActivities } from '../../lib/services/activities';
  import { deleteCommands } from '../../lib/services/commands';
  import { getHub } from '../../lib/services/hub.svelte';
  import type { HubHttpClient } from '../../lib/services/http';
  import type { Device, DeviceCommand } from '../../lib/services/types';
  import { errorMessage } from '../../lib/util/errors';
  import { changeIrCommands, isIrCommand, usersOf } from './bulk-commands';
  import { COMMAND_PORTS, COMMAND_REPEATS } from './command-form';
  import { holdClassOptions, isLockedCommand } from './devices';
  import IrPortsField from './IrPortsField.svelte';
  import { anyRemoteSendsIr } from './settings/device-form';

  /** What to do with the commands selected on a device's page (#1440). */
  interface Props {
    device: Device;
    /** The selected commands the list shows; what the search hides is left out. */
    selected: readonly DeviceCommand[];
    hidden: number;
    /** How many commands the list shows. */
    shown: number;
    /** Every device: their own sequences may send these commands. */
    devices: readonly Device[];
    http: Pick<HubHttpClient, 'get' | 'post'>;
    reload: () => Promise<unknown>;
    onselectall: () => void;
    onclear: () => void;
    ondone: () => void;
  }

  let {
    device,
    selected,
    hidden,
    shown,
    devices,
    http,
    reload,
    onselectall,
    onclear,
    ondone,
  }: Props = $props();

  let busy = $state(false);
  let confirming = $state(false);
  let editing = $state(false);
  let usedBy = $state<string[] | null>([]);
  let change = $state({ repeats: false, port: false, commandClass: false });
  let repeats = $state<number>(COMMAND_REPEATS.hubDefault);
  let port = $state(0);
  let commandClass = $state<string>('auto');

  const deletable = $derived(selected.filter((command) => !isLockedCommand(device, command)));
  const infrared = $derived(selected.filter((command) => isIrCommand(device, command)));
  const outputs = $derived(getHub().snapshot?.hub.ir_outputs ?? 3);
  const portOptions = $derived(
    COMMAND_PORTS.map((each) => ({
      value: String(each),
      label: each === 0 ? t('commands.port_0') : t(`device_settings.port_${each}`),
    })),
  );

  async function askDelete(): Promise<void> {
    busy = true;
    try {
      const { activities } = await getActivities(http);
      usedBy = usersOf(device, deletable, activities, devices);
    } catch {
      usedBy = null;
    } finally {
      busy = false;
    }
    confirming = true;
  }

  function openEdit(): void {
    change = { repeats: false, port: false, commandClass: false };
    repeats = COMMAND_REPEATS.hubDefault;
    port = 0;
    commandClass = 'auto';
    editing = true;
  }

  /** Runs one action and reads the list again, also after a failure: a part may be stored. */
  async function run(action: () => Promise<string>): Promise<void> {
    if (busy) return;
    confirming = false;
    editing = false;
    busy = true;
    try {
      const done = await action();
      ondone();
      appSnackbar().show(done);
    } catch (error) {
      appSnackbar().show(t('commands.bulk_failed', { error: errorMessage(error) }));
    } finally {
      // The inventory says itself when it cannot be read.
      await reload().catch(() => undefined);
      busy = false;
    }
  }

  const remove = () =>
    run(async () =>
      t('commands.bulk_deleted', { count: await deleteCommands(http, device.id, deletable) }),
    );

  const apply = () =>
    run(async () => {
      const count = infrared.length;
      await changeIrCommands(http, device.id, infrared, {
        ...(change.repeats && { repeats }),
        ...(change.port && { port }),
        ...(change.commandClass && {
          commandClass: commandClass as 'auto' | 'repeatable' | 'fire_once',
        }),
      });
      return t('commands.bulk_changed', { count });
    });
</script>

<div class="bar" role="group" aria-label={t('commands.bulk_label')}>
  <div class="count" role="status">
    <span>{t('commands.bulk_count', { count: selected.length })}</span>
    {#if hidden > 0}
      <span class="note">{t('commands.bulk_hidden', { count: hidden })}</span>
    {/if}
  </div>
  <Button
    variant="text"
    disabled={busy || shown === 0 || selected.length === shown}
    onclick={onselectall}
  >
    {t('commands.bulk_all')}
  </Button>
  <Button variant="text" disabled={busy || selected.length + hidden === 0} onclick={onclear}>
    {t('commands.bulk_none')}
  </Button>
  <Button variant="tonal" disabled={busy || infrared.length === 0} onclick={openEdit}>
    {t('commands.bulk_edit')}
  </Button>
  <Button
    variant="outlined"
    disabled={busy || deletable.length === 0}
    onclick={() => void askDelete()}
  >
    {t('commands.bulk_delete')}
  </Button>
</div>

<Dialog
  open={confirming}
  destructive
  title={t('commands.bulk_delete_title', { count: deletable.length })}
  message={t('commands.bulk_delete_message', { device: device.name })}
  confirmLabel={t('actions.delete')}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => void remove()}
  oncancel={() => (confirming = false)}
>
  {#if usedBy === null}
    <p class="note">{t('commands.bulk_users_unknown')}</p>
  {:else if usedBy.length > 0}
    <p class="note">{t('commands.bulk_used', { names: formatList(usedBy) })}</p>
  {/if}
  {#if deletable.length < selected.length}
    <p class="note">{t('commands.locked_hint')}</p>
  {/if}
</Dialog>

<Dialog
  open={editing}
  title={t('commands.bulk_edit_title', { count: infrared.length })}
  message={t('commands.bulk_edit_message')}
  confirmLabel={t('actions.save')}
  confirmDisabled={!change.repeats && !change.port && !change.commandClass}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => void apply()}
  oncancel={() => (editing = false)}
>
  <div class="fields">
    {#if infrared.length < selected.length}
      <p class="note">
        {t('commands.bulk_not_ir', { count: selected.length - infrared.length })}
      </p>
    {/if}
    <SwitchRow label={t('commands.repeats_label')} bind:checked={change.repeats} />
    {#if change.repeats}
      <Stepper
        label={t('commands.repeats_label')}
        decrementLabel={t('commands.repeats_less')}
        incrementLabel={t('commands.repeats_more')}
        min={COMMAND_REPEATS.min}
        max={COMMAND_REPEATS.max}
        bind:value={repeats}
      />
    {/if}
    <SwitchRow label={t('commands.port_label')} bind:checked={change.port} />
    {#if change.port}
      <IrPortsField
        label={t('commands.port_label')}
        {outputs}
        options={portOptions}
        useDevice={t('commands.port_0')}
        remote={anyRemoteSendsIr(getHub().rfStatus?.slots)}
        devicePort={device.controlPort ?? 7}
        value={port}
        onchange={(value) => (port = value)}
      />
    {/if}
    <SwitchRow label={t('commands.hold_class_label')} bind:checked={change.commandClass} />
    {#if change.commandClass}
      <RadioGroup
        label={t('commands.hold_class_label')}
        options={holdClassOptions()}
        bind:value={commandClass}
      />
    {/if}
  </div>
</Dialog>

<style>
  .bar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: var(--space-2);
  }

  .count {
    display: flex;
    flex-direction: column;
    margin-inline-end: auto;
  }

  .note {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-label);
  }

  .fields {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
  }
</style>
