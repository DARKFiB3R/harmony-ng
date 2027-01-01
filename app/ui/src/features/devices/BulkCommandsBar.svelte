<script lang="ts">
  import Button from '../../lib/components/Button.svelte';
  import Dialog from '../../lib/components/Dialog.svelte';
  import SelectField from '../../lib/components/SelectField.svelte';
  import TextField from '../../lib/components/TextField.svelte';
  import { appSnackbar } from '../../lib/components/snackbar.svelte.js';
  import { deleteCommand, saveCommand } from '../../lib/services/commands';
  import type { HubHttpClient } from '../../lib/services/http';
  import type { InventoryStore } from '../../lib/services/inventory.svelte';
  import type { CommandClass, Device, DeviceCommand } from '../../lib/services/types';
  import { errorMessage } from '../../lib/util/errors';

  interface Props {
    device: Device;
    selectedCommands: readonly DeviceCommand[];
    filteredCount: number;
    http: Pick<HubHttpClient, 'post'>;
    inventory: Pick<InventoryStore, 'load'>;
    onselectall: () => void;
    onclear: () => void;
    ondone: () => void;
  }

  let {
    device,
    selectedCommands,
    filteredCount,
    http,
    inventory,
    onselectall,
    onclear,
    ondone,
  }: Props = $props();

  let busy = $state(false);
  let confirmingDelete = $state(false);
  let editingIr = $state(false);
  let repeatsInput = $state('');
  let portInput = $state('');
  let classInput = $state('');

  const count = $derived(selectedCommands.length);

  async function bulkDelete(): Promise<void> {
    if (count === 0) return;
    busy = true;
    let deleted = 0;
    let failed = 0;
    try {
      for (const cmd of selectedCommands) {
        try {
          await deleteCommand(http, device.id, cmd);
          deleted++;
        } catch {
          failed++;
        }
      }
      await inventory.load();
      confirmingDelete = false;
      ondone();
      appSnackbar().show(
        failed === 0
          ? `Deleted ${deleted} command${deleted === 1 ? '' : 's'}.`
          : `Deleted ${deleted} command${deleted === 1 ? '' : 's'} (${failed} failed).`,
      );
    } catch (error) {
      appSnackbar().show(`Bulk delete failed: ${errorMessage(error)}`);
    } finally {
      busy = false;
    }
  }

  function openIrEdit(): void {
    repeatsInput = '';
    portInput = '';
    classInput = '';
    editingIr = true;
  }

  async function applyIrEdit(): Promise<void> {
    if (count === 0) return;
    const repeatsVal = repeatsInput.trim() === '' ? undefined : Number(repeatsInput);
    const portVal = portInput.trim() === '' ? undefined : Number(portInput);
    if (
      repeatsVal !== undefined &&
      (!Number.isInteger(repeatsVal) || repeatsVal < 0 || repeatsVal > 20)
    ) {
      appSnackbar().show('Repeats must be a whole number between 0 and 20.');
      return;
    }
    if (portVal !== undefined && (!Number.isInteger(portVal) || portVal < 0 || portVal > 7)) {
      appSnackbar().show('IR port mask must be between 0 and 7.');
      return;
    }
    if (repeatsVal === undefined && portVal === undefined && classInput === '') {
      editingIr = false;
      return;
    }

    busy = true;
    let updated = 0;
    let failed = 0;
    try {
      for (const cmd of selectedCommands) {
        try {
          await saveCommand(
            http,
            device.id,
            {
              name: cmd.name,
              ...(repeatsVal !== undefined ? { repeats: repeatsVal } : {}),
              ...(portVal !== undefined ? { port: portVal } : {}),
              ...(classInput !== '' ? { commandClass: classInput as CommandClass } : {}),
            },
            cmd,
          );
          updated++;
        } catch {
          failed++;
        }
      }
      await inventory.load();
      editingIr = false;
      ondone();
      appSnackbar().show(
        failed === 0
          ? `Updated ${updated} command${updated === 1 ? '' : 's'}.`
          : `Updated ${updated} command${updated === 1 ? '' : 's'} (${failed} failed).`,
      );
    } catch (error) {
      appSnackbar().show(`Bulk edit failed: ${errorMessage(error)}`);
    } finally {
      busy = false;
    }
  }
</script>

<div class="bulk-bar" role="region" aria-label="Bulk command actions">
  <span class="bulk-count">{count} selected</span>
  <Button variant="text" disabled={busy || filteredCount === 0} onclick={onselectall}>
    Select all ({filteredCount})
  </Button>
  <Button variant="text" disabled={busy || count === 0} onclick={onclear}>Deselect all</Button>
  <Button variant="tonal" disabled={busy || count === 0} onclick={openIrEdit}>Bulk edit IR</Button>
  <Button
    variant="outlined"
    disabled={busy || count === 0}
    onclick={() => (confirmingDelete = true)}
  >
    Delete selected
  </Button>
</div>

<Dialog
  open={confirmingDelete}
  destructive
  title="Delete {count} selected command{count === 1 ? '' : 's'}?"
  message="Selected commands will be permanently removed from {device.name}. Check that none are still used in activities, button maps, or sequences."
  confirmLabel="Delete"
  cancelLabel="Cancel"
  onconfirm={() => void bulkDelete()}
  oncancel={() => (confirmingDelete = false)}
/>

<Dialog
  open={editingIr}
  title="Bulk edit IR settings ({count})"
  message="Leave any field blank to keep each command's current value."
  confirmLabel="Apply"
  cancelLabel="Cancel"
  onconfirm={() => void applyIrEdit()}
  oncancel={() => (editingIr = false)}
>
  <div class="ir-fields">
    <TextField
      type="number"
      label="Repeats (0–20)"
      placeholder="Keep existing"
      bind:value={repeatsInput}
    />
    <TextField
      type="number"
      label="IR port mask (0 = device default, 1–7)"
      placeholder="Keep existing"
      bind:value={portInput}
    />
    <SelectField
      label="Hold / button behavior"
      value={classInput}
      options={[
        { value: '', label: 'Keep existing' },
        { value: 'auto', label: 'Auto' },
        { value: 'repeatable', label: 'Repeatable (hold)' },
        { value: 'fire_once', label: 'Fire once' },
      ]}
      onchange={(v) => (classInput = v)}
    />
  </div>
</Dialog>

<style>
  .bulk-bar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: var(--space-2);
    padding: var(--space-2) var(--space-3);
    border-radius: var(--radius-md);
    background: var(--surface-variant);
  }
  .bulk-count {
    font-weight: 600;
    margin-inline-end: auto;
  }
  .ir-fields {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
  }
</style>
