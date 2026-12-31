<script lang="ts">
  import { onMount } from 'svelte';
  import Banner from '../../../lib/components/Banner.svelte';
  import Button from '../../../lib/components/Button.svelte';
  import EmptyState from '../../../lib/components/EmptyState.svelte';
  import ListGroup from '../../../lib/components/ListGroup.svelte';
  import ListRow from '../../../lib/components/ListRow.svelte';
  import SaveBar from '../../../lib/components/SaveBar.svelte';
  import SelectField from '../../../lib/components/SelectField.svelte';
  import SectionLabel from '../../../lib/components/SectionLabel.svelte';
  import { appSnackbar } from '../../../lib/components/snackbar.svelte.js';
  import StatusDot from '../../../lib/components/StatusDot.svelte';
  import SwitchRow from '../../../lib/components/SwitchRow.svelte';
  import TextField from '../../../lib/components/TextField.svelte';
  import { t } from '../../../lib/i18n/index.svelte';
  import { guardUnsavedChanges } from '../../../lib/router/router.svelte';
  import { appHubHttp, appInventory, appSession } from '../../../lib/services/app-hub';
  import { getHub, type HubStore } from '../../../lib/services/hub.svelte';
  import type { HubHttpClient } from '../../../lib/services/http';
  import type { InventoryStore } from '../../../lib/services/inventory.svelte';
  import { getMqttStatus, saveMqtt } from '../../../lib/services/mqtt';
  import type { SessionStore } from '../../../lib/services/session.svelte';
  import type {
    MqttCommandRole,
    MqttStatus,
    MqttStatusResponse,
    MqttTlsVerify,
  } from '../../../lib/services/types';
  import ActionBuilder from './ActionBuilder.svelte';
  import HaBridgeSection from './HaBridgeSection.svelte';
  import HomeAssistantSection from './HomeAssistantSection.svelte';
  import {
    mqttChanges,
    mqttErrors,
    mqttFailure,
    mqttForm,
    mqttStatusOf,
    mqttTrustHint,
    setTls,
    type MqttForm,
  } from './mqtt-form';
  import TopicsReference from './TopicsReference.svelte';
  import { errorMessage } from '../../../lib/util/errors';

  /**
   * Settings, Integrations (docs/UI_DESIGN.md 7.6): the MQTT broker and its live state, the topics
   * and the Home Assistant script, the action builder, rediscovery and the Logitech-compatible mode.
   */
  interface Props {
    http?: Pick<HubHttpClient, 'get' | 'post'>;
    hub?: Pick<HubStore, 'mqttStatus' | 'haBridge' | 'snapshot' | 'sendCommand'>;
    /** The devices of the action builder. */
    inventory?: Pick<InventoryStore, 'devices' | 'error' | 'follow' | 'load'>;
    session?: Pick<SessionStore, 'role'>;
  }

  let {
    http = appHubHttp,
    hub = getHub(),
    inventory = appInventory(),
    session = appSession(),
  }: Props = $props();

  let saved = $state.raw<MqttStatusResponse | null>(null);
  let form = $state<MqttForm>(mqttForm(undefined));
  let loadError = $state('');
  let saving = $state(false);

  const savedForm = $derived(mqttForm(saved?.config));
  const changes = $derived(mqttChanges(form, savedForm));
  const dirty = $derived(Object.keys(changes).length > 0);
  const errors = $derived(mqttErrors(form));
  const firstError = $derived(Object.values(errors)[0]);

  // The broker's state as the Hub pushes it (docs/API.md 10.13a), else as last read.
  const live = $derived<MqttStatus | null>(hub.mqttStatus ?? (saved && mqttStatusOf(saved)));
  const liveTone = $derived(live?.connected ? 'live' : live?.enabled ? 'attention' : 'inactive');
  const liveLabel = $derived(
    t(live?.connected ? 'mqtt.connected' : live?.enabled ? 'mqtt.disconnected' : 'mqtt.off'),
  );
  const failure = $derived(mqttFailure(live));
  // Rediscovery goes through the broker with the topic the Hub uses now, not one being typed.
  const baseTopic = $derived(live?.baseTopic || savedForm.baseTopic);
  // Older firmware without the bridge does not announce `ha_bridge` and answers 404 (docs/API.md 1.2).
  const hasHaBridge = $derived(hub.snapshot?.hub.capabilities.includes('ha_bridge') ?? false);

  function show(status: MqttStatusResponse): void {
    saved = status;
    form = mqttForm(status.config);
  }

  async function load(): Promise<void> {
    loadError = '';
    try {
      show(await getMqttStatus(http));
    } catch (error) {
      loadError = errorMessage(error);
    }
  }

  guardUnsavedChanges(() => dirty, { saving: () => saving });
  onMount(() => void load());

  async function save(): Promise<void> {
    if (firstError) return;
    saving = true;
    try {
      await saveMqtt(http, changes);
      // The answer says nothing of what was stored: read it.
      show(await getMqttStatus(http));
      appSnackbar().show(t('mqtt.saved'));
    } catch (error) {
      appSnackbar().show(t('mqtt.save_failed', { error: errorMessage(error) }));
    } finally {
      saving = false;
    }
  }
</script>

{#if !saved}
  {#if loadError}
    <EmptyState message={t('mqtt.load_failed', { error: loadError })}>
      {#snippet action()}
        <Button onclick={() => void load()}>{t('actions.retry')}</Button>
      {/snippet}
    </EmptyState>
  {:else}
    <p class="note" role="status">{t('app.loading')}</p>
  {/if}
{:else}
  <SectionLabel label={t('mqtt.title')} id="mqtt-label" />
  <ListGroup labelledby="mqtt-label">
    <ListRow
      title={t('mqtt.state')}
      subtitle={live?.broker ? `${live.broker}:${live.port}` : undefined}
    >
      {#snippet trailing()}<StatusDot label={liveLabel} tone={liveTone} />{/snippet}
    </ListRow>
  </ListGroup>
  {#if failure}
    <div class="failure"><Banner tone="warning" message={failure} /></div>
  {/if}
  <p class="hint">{mqttTrustHint(savedForm)}</p>

  <div class="switches">
    <SwitchRow label={t('mqtt.enabled')} bind:checked={form.enabled} />
  </div>
  <div class="fields">
    <TextField
      label={t('mqtt.host')}
      placeholder="192.168.1.5"
      autocomplete="off"
      error={errors.host && t(errors.host)}
      bind:value={form.host}
    />
    <TextField
      type="number"
      label={t('mqtt.port')}
      min="1"
      max="65535"
      error={errors.port && t(errors.port)}
      bind:value={() => form.port, (port) => (form.port = Number(port))}
    />
    <!-- A Hub without TLS for MQTT would store the switch and connect in clear. -->
    {#if saved.tls !== undefined}
      <SwitchRow
        label={t('mqtt.tls')}
        description={t('mqtt.tls_hint')}
        bind:checked={() => form.tls, (on) => setTls(form, on)}
      />
      {#if form.tls}
        <SelectField
          label={t('mqtt.tls_check')}
          options={[
            { value: 'verify', label: t('mqtt.check_verify') },
            { value: 'ca', label: t('mqtt.check_ca') },
            { value: 'insecure', label: t('mqtt.check_insecure') },
          ]}
          hint={form.tlsVerify === 'insecure' ? t('mqtt.check_insecure_hint') : undefined}
          bind:value={() => form.tlsVerify, (check) => (form.tlsVerify = check as MqttTlsVerify)}
        />
        {#if form.tlsVerify === 'ca'}
          <TextField
            label={t('mqtt.ca')}
            rows={6}
            code
            placeholder="-----BEGIN CERTIFICATE-----"
            hint={t('mqtt.ca_hint')}
            error={errors.tlsCa && t(errors.tlsCa)}
            bind:value={form.tlsCa}
          />
        {/if}
      {/if}
    {/if}
    <TextField
      label={t('mqtt.username')}
      autocomplete="off"
      hint={t('mqtt.username_hint')}
      bind:value={form.username}
    />
    <TextField
      type="password"
      label={t('mqtt.password')}
      autocomplete="new-password"
      hint={t(saved.config?.has_password ? 'mqtt.password_kept' : 'mqtt.password_none')}
      showPasswordLabel={t('actions.show_password')}
      hidePasswordLabel={t('actions.hide_password')}
      bind:value={form.password}
    />
    {#if saved.commandRole !== undefined}
      <SelectField
        label={t('mqtt.command_role')}
        options={[
          { value: 'admin', label: t('mqtt.command_role_admin') },
          { value: 'user', label: t('mqtt.command_role_user') },
        ]}
        hint={form.commandRole === 'user' ? t('mqtt.command_role_hint') : undefined}
        bind:value={() => form.commandRole, (role) => (form.commandRole = role as MqttCommandRole)}
      />
    {/if}
    <TextField
      label={t('mqtt.base_topic')}
      autocomplete="off"
      error={errors.baseTopic && t(errors.baseTopic)}
      bind:value={form.baseTopic}
    />
    <TextField
      label={t('mqtt.client_id')}
      autocomplete="off"
      placeholder={saved.defaultClientId}
      hint={t('mqtt.client_id_hint')}
      error={errors.clientId && t(errors.clientId)}
      bind:value={form.clientId}
    />
    <TextField
      label={t('mqtt.discovery_prefix')}
      autocomplete="off"
      error={errors.discoveryPrefix && t(errors.discoveryPrefix)}
      bind:value={form.discoveryPrefix}
    />
  </div>
  <div class="switches">
    <SwitchRow
      label={t('mqtt.ha_discovery')}
      description={t('mqtt.ha_discovery_hint')}
      bind:checked={form.haDiscovery}
    />
  </div>

  <TopicsReference baseTopic={savedForm.baseTopic} />

  {#if hasHaBridge}
    <HaBridgeSection {http} {hub} {session} />
  {/if}

  <HomeAssistantSection
    {http}
    {baseTopic}
    commandRole={live?.commandRole}
    canRediscover={live?.connected === true && live.haDiscovery}
  />

  <ActionBuilder {inventory} {hub} />

  <SaveBar
    label={t('actions.save')}
    {dirty}
    {saving}
    problem={firstError && t(firstError)}
    onsave={() => void save()}
  />
{/if}

<style>
  .fields {
    display: flex;
    flex-direction: column;
    gap: var(--space-4);
    margin-top: var(--space-4);
  }

  .switches {
    display: flex;
    flex-direction: column;
    gap: var(--space-2);
    margin-top: var(--space-4);
  }

  .failure {
    margin-top: var(--space-2);
  }

  .hint {
    margin: var(--space-2) 0 0;
    color: var(--text-variant);
    font-size: var(--size-label);
    line-height: 1.4;
  }

  .note {
    margin: 0;
    color: var(--text-variant);
    font-size: var(--size-body);
  }
</style>
