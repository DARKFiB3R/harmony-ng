<script lang="ts">
  import Button from '../../../lib/components/Button.svelte';
  import Dialog from '../../../lib/components/Dialog.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import SwitchRow from '../../../lib/components/SwitchRow.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { appSnackbar } from '../../../lib/components/snackbar.svelte.js';
  import type { HubHttpClient } from '../../../lib/services/http';
  import { errorMessage } from '../../../lib/util/errors';

  interface Props {
    http: HubHttpClient;
  }

  let { http }: Props = $props();

  let keepNetwork = $state(true);
  let confirming = $state(false);
  let confirmText = $state('');
  let resetting = $state(false);

  function openConfirm(): void {
    confirmText = '';
    confirming = true;
  }

  async function runReset(): Promise<void> {
    if (confirmText.trim() !== 'RESET') return;
    resetting = true;
    try {
      await http.post('/api/system', {
        action: 'reset_config',
        confirm: 'RESET',
        keepNetwork,
      });
      confirming = false;
      appSnackbar().show('Configuration reset started. The Hub is restarting.');
    } catch (error) {
      appSnackbar().show(`Reset failed: ${errorMessage(error)}`);
    } finally {
      resetting = false;
    }
  }
</script>

<section class="reset-config" aria-labelledby="reset-config-label">
  <SectionLabel label="Reset configuration" id="reset-config-label" />
  <p class="note">
    Removes all devices, activities, sequences, favorites, button maps, and plugin settings to
    return the Hub to a clean Harmony-NG baseline.
  </p>
  <SwitchRow
    label="Keep Wi-Fi and network settings"
    description="When off, saved Wi-Fi and network configuration files are also removed."
    bind:checked={keepNetwork}
    disabled={resetting}
  />
  <div>
    <Button variant="outlined" disabled={resetting} onclick={openConfirm}>
      Reset to clean config
    </Button>
  </div>
</section>

<Dialog
  open={confirming}
  destructive
  title="Reset to clean configuration?"
  message="Type RESET to confirm. This cannot be undone unless you have a backup."
  confirmLabel="Reset Hub"
  cancelLabel="Cancel"
  onconfirm={() => void runReset()}
  oncancel={() => (confirming = false)}
>
  <TextField label="Confirmation" placeholder="RESET" bind:value={confirmText} />
</Dialog>

<style>
  .reset-config {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
    margin-top: var(--space-5);
  }
  .note {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-caption);
  }
</style>
