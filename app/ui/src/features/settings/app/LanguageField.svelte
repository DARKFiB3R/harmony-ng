<script lang="ts">
  import { onMount } from 'svelte';
  import { SvelteSet } from 'svelte/reactivity';
  import Button from '../../../lib/components/Button.svelte';
  import SelectField from '../../../lib/components/SelectField.svelte';
  import {
    appSnackbar,
    showFailure,
    type SnackbarService,
  } from '../../../lib/components/snackbar.svelte.js';
  import {
    detectBrowserLocale,
    followBrowserLocale,
    getCatalogKeysHash,
    getLocale,
    isFollowingBrowser,
    isLocale,
    isOnDemandLocales,
    LOCALES,
    LocaleNotInstalledError,
    setLocale,
    t,
    type Locale,
  } from '../../../lib/i18n/index.svelte';
  import { appHubHttp, appSession } from '../../../lib/services/app-hub';
  import { HubError } from '../../../lib/services/http';
  import {
    checkLocalePack,
    deleteLocalePack,
    installLocalePack,
    listInstalledLocales,
    uploadLocalePack,
  } from '../../../lib/services/locales';
  import { errorMessage } from '../../../lib/util/errors';

  /**
   * The app's language (docs/UI_INVENTORY.md 2.1.04, UI_DESIGN.md 7.6 App), kept on this device.
   * Each language by its own name, after "System", which forgets the choice and follows the
   * browser language. On Hub builds with on-demand languages, picking an uninstalled language
   * offers to download it from the signed release source (or upload a pack offline).
   */
  interface Props {
    snackbar?: Pick<SnackbarService, 'show'>;
  }

  let { snackbar = appSnackbar() }: Props = $props();

  const SYSTEM = 'system';
  const onDemand = isOnDemandLocales();
  const canManage = $derived(appSession().status === 'open' || appSession().role === 'admin');

  let installed = $state<Set<Locale>>(new Set(['en']));
  let pendingInstall = $state<Locale | null>(null);
  let busy = $state(false);
  let fileInput = $state<HTMLInputElement>();

  function localeName(code: Locale): string {
    return LOCALES.find((entry) => entry.code === code)?.name ?? code;
  }

  async function refreshInstalled(): Promise<void> {
    if (!onDemand) return;
    try {
      const list = await listInstalledLocales(appHubHttp);
      const next = new SvelteSet<Locale>(['en']);
      for (const item of list) {
        // one of another version is not shown by the app: installed again, it is
        if (isLocale(item.code) && item.keysHash === getCatalogKeysHash()) next.add(item.code);
      }
      installed = next;
    } catch {
      // Offline or unauthenticated: leave the current list as-is.
    }
  }

  onMount(() => {
    void refreshInstalled();
  });

  // While the browser language could not be loaded, the field shows the language in use, so
  // picking "System" tries again.
  function current(): string {
    return isFollowingBrowser() && getLocale() === detectBrowserLocale() ? SYSTEM : getLocale();
  }

  // Follows the language the app shows, also when two picks overlap and the earlier one fails;
  // a pick sets it until then.
  let value = $derived<string>(current());
  const options = $derived([
    {
      value: SYSTEM,
      label: t('app_settings.language_system', {
        language: localeName(detectBrowserLocale()),
      }),
    },
    ...LOCALES.map((locale) => ({
      value: locale.code,
      label:
        onDemand && locale.code !== 'en' && !installed.has(locale.code)
          ? `${locale.name} (${t('app_settings.language_not_installed_short')})`
          : locale.name,
    })),
  ]);

  async function choose(code: string): Promise<void> {
    pendingInstall = null;
    try {
      if (code === SYSTEM) await followBrowserLocale();
      else if (isLocale(code)) await setLocale(code);
    } catch (error) {
      value = current();
      if (error instanceof LocaleNotInstalledError) {
        pendingInstall = error.code;
        return;
      }
      showFailure(snackbar, t('app_settings.language_failed', { error: errorMessage(error) }));
    }
  }

  async function install(code: Locale): Promise<void> {
    busy = true;
    try {
      await installLocalePack(appHubHttp, code, getCatalogKeysHash());
      installed = new Set([...installed, code]);
      await setLocale(code);
      pendingInstall = null;
      snackbar.show(t('app_settings.language_installed', { language: localeName(code) }), {});
    } catch (error) {
      const otherVersion = error instanceof HubError && error.status === 409;
      showFailure(
        snackbar,
        otherVersion
          ? t('app_settings.language_update_first', { language: localeName(code) })
          : t('app_settings.language_failed', { error: errorMessage(error) }),
      );
    } finally {
      busy = false;
    }
  }

  async function upload(code: Locale, file: File): Promise<void> {
    busy = true;
    try {
      await checkLocalePack(file, code);
    } catch {
      showFailure(snackbar, t('app_settings.language_wrong_pack', { language: localeName(code) }));
      busy = false;
      return;
    }
    try {
      await uploadLocalePack(appHubHttp, code, file, getCatalogKeysHash());
      installed = new Set([...installed, code]);
      await setLocale(code);
      pendingInstall = null;
      snackbar.show(t('app_settings.language_installed', { language: localeName(code) }), {});
    } catch (error) {
      showFailure(snackbar, t('app_settings.language_failed', { error: errorMessage(error) }));
    } finally {
      busy = false;
    }
  }

  async function remove(code: Locale): Promise<void> {
    busy = true;
    try {
      if (getLocale() === code) await setLocale('en');
      await deleteLocalePack(appHubHttp, code);
      const next = new SvelteSet(installed);
      next.delete(code);
      installed = next;
      snackbar.show(t('app_settings.language_removed', { language: localeName(code) }), {});
    } catch (error) {
      showFailure(snackbar, t('app_settings.language_failed', { error: errorMessage(error) }));
    } finally {
      busy = false;
    }
  }
</script>

<div class="language-field">
  <SelectField
    label={t('app_settings.language')}
    hint={t('app_settings.language_hint')}
    bind:value
    {options}
    disabled={busy}
    onchange={choose}
  />

  {#if onDemand && pendingInstall}
    {@const target = pendingInstall}
    <div class="language-pack-box" role="status">
      <p class="language-pack-text">
        {t('app_settings.language_not_installed', { language: localeName(target) })}
      </p>
      {#if canManage}
        <div class="language-pack-actions">
          <Button variant="filled" disabled={busy} onclick={() => install(target)}>
            {busy
              ? t('app_settings.language_installing', { language: localeName(target) })
              : t('app_settings.language_install')}
          </Button>
          <Button variant="outlined" disabled={busy} onclick={() => fileInput?.click()}>
            {t('app_settings.language_upload')}
          </Button>
          <input
            bind:this={fileInput}
            class="sr-only"
            type="file"
            accept=".gz,application/gzip"
            onchange={(event) => {
              const file = (event.currentTarget as HTMLInputElement).files?.[0];
              if (file) void upload(target, file);
              (event.currentTarget as HTMLInputElement).value = '';
            }}
          />
        </div>
      {:else}
        <p class="language-pack-hint">
          {t('app_settings.language_admin_required', { language: localeName(target) })}
        </p>
      {/if}
    </div>
  {/if}

  {#if onDemand && canManage && getLocale() !== 'en' && installed.has(getLocale())}
    <div class="language-remove-row">
      <Button variant="text" disabled={busy} onclick={() => remove(getLocale())}>
        {t('app_settings.language_remove', { language: localeName(getLocale()) })}
      </Button>
    </div>
  {/if}
</div>

<style>
  .language-field {
    display: flex;
    flex-direction: column;
    gap: var(--space-3);
  }

  .language-pack-box {
    display: flex;
    flex-direction: column;
    gap: var(--space-2);
    padding: var(--space-3);
    border-radius: var(--radius-control);
    border: 1px solid var(--border);
    background: var(--surface-2);
  }

  .language-pack-text,
  .language-pack-hint {
    margin: 0;
    color: var(--text-muted);
    font-size: var(--text-sm);
  }

  .language-pack-actions,
  .language-remove-row {
    display: flex;
    flex-wrap: wrap;
    gap: var(--space-2);
    align-items: center;
  }

  .sr-only {
    position: absolute;
    width: 1px;
    height: 1px;
    overflow: hidden;
    clip-path: inset(50%);
    white-space: nowrap;
  }
</style>
