<script lang="ts">
  import Button from '../../../lib/components/Button.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import { formatList, t } from '../../../lib/i18n/index.svelte';
  import type { Device } from '../../../lib/services/types';
  import { exportDeviceJson, leftOut } from '../device-json';

  /** Saves the device, as the Hub has it, as a file for another Hub (#1367). */
  let { device }: { device: Device } = $props();

  const missing = $derived(leftOut(device).map((key) => t(key)));
</script>

<section aria-labelledby="ds-file">
  <SectionLabel label={t('device_file.section')} id="ds-file" />
  <p>{t('device_file.help')}</p>
  {#if missing.length > 0}
    <p>{t('device_file.left_out', { parts: formatList(missing) })}</p>
  {/if}
  <div>
    <Button variant="outlined" onclick={() => exportDeviceJson(device)}>
      {t('device_file.export')}
    </Button>
  </div>
</section>

<style>
  section {
    display: flex;
    flex-direction: column;
    gap: var(--space-2);
  }

  p {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-label);
    line-height: 1.5;
  }
</style>
