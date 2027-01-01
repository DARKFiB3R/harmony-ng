<script lang="ts">
  import Button from '../../../lib/components/Button.svelte';
  import Dialog from '../../../lib/components/Dialog.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import SwitchRow from '../../../lib/components/SwitchRow.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { appSnackbar } from '../../../lib/components/snackbar.svelte.js';
  import { t } from '../../../lib/i18n/index.svelte';
  import type { HubHttpClient } from '../../../lib/services/http';
  import { FACTORY_RESET_WORD, resetConfiguration } from '../../../lib/services/system';
  import { errorMessage } from '../../../lib/util/errors';

  /** Back to a Hub as just installed, still on Harmony-NG (#1386): a word to type, then a restart. */
  let { http }: { http: Pick<HubHttpClient, 'get' | 'post'> } = $props();

  let keepNetwork = $state(true);
  let confirming = $state(false);
  let word = $state('');
  let sending = $state(false);

  const wordTyped = $derived(word.trim().toUpperCase() === FACTORY_RESET_WORD);

  async function run(): Promise<void> {
    if (!wordTyped || sending) return;
    sending = true;
    try {
      await resetConfiguration(http, keepNetwork);
      appSnackbar().show(t('reset_config.started'));
    } catch (error) {
      appSnackbar().show(t('reset_config.failed', { error: errorMessage(error) }));
    } finally {
      confirming = false;
      sending = false;
    }
  }
</script>

<section aria-labelledby="reset-config-label">
  <SectionLabel label={t('reset_config.title')} id="reset-config-label" />
  <p>{t('reset_config.removed')}</p>
  <p>{t('reset_config.kept')}</p>
  <SwitchRow
    label={t('reset_config.keep_network')}
    description={t('reset_config.keep_network_hint')}
    bind:checked={keepNetwork}
    disabled={sending}
  />
  <div>
    <Button
      variant="outlined"
      disabled={sending}
      onclick={() => {
        word = '';
        confirming = true;
      }}
    >
      {t('reset_config.start')}
    </Button>
  </div>
</section>

<Dialog
  open={confirming}
  destructive
  title={t('reset_config.confirm_title')}
  message={t(keepNetwork ? 'reset_config.confirm_message' : 'reset_config.confirm_message_network')}
  confirmLabel={t('reset_config.confirm')}
  confirmDisabled={!wordTyped || sending}
  cancelLabel={t('actions.cancel')}
  onconfirm={() => void run()}
  oncancel={() => {
    if (!sending) confirming = false;
  }}
>
  <TextField
    label={t('revert.word', { word: FACTORY_RESET_WORD })}
    autocomplete="off"
    bind:value={word}
  />
</Dialog>

<style>
  section {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
  }

  p {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-label);
    line-height: 1.5;
  }
</style>
