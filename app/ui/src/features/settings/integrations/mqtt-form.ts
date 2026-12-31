import { t, type MessageKey } from '../../../lib/i18n/index.svelte';
import type {
  MqttCommandRole,
  MqttConfig,
  MqttSaveRequest,
  MqttStatus,
  MqttStatusResponse,
  MqttTlsVerify,
} from '../../../lib/services/types';
import { byteLength } from '../../../lib/util/text';

/** The broker settings as the page edits them (docs/API.md 8.1). */
export interface MqttForm {
  enabled: boolean;
  host: string;
  port: number;
  username: string;
  /** Empty: the stored password is kept. */
  password: string;
  baseTopic: string;
  clientId: string;
  discoveryPrefix: string;
  haDiscovery: boolean;
  commandRole: MqttCommandRole;
  tls: boolean;
  tlsVerify: MqttTlsVerify;
  tlsCa: string;
}

export type MqttField = 'tlsCa' | 'host' | 'port' | 'baseTopic' | 'clientId' | 'discoveryPrefix';

export const DEFAULT_BASE_TOPIC = 'harmony/hub';
const DEFAULT_PORT = 1883;
const DEFAULT_TLS_PORT = 8883;
const DEFAULT_DISCOVERY_PREFIX = 'homeassistant';

/** The form as stored, with the Hub's defaults for what a first configuration lacks. */
export function mqttForm(config: Partial<MqttConfig> | undefined): MqttForm {
  return {
    enabled: config?.enabled ?? false,
    host: config?.host ?? '',
    port: config?.port || DEFAULT_PORT,
    username: config?.username ?? '',
    password: '',
    baseTopic: config?.baseTopic || DEFAULT_BASE_TOPIC,
    clientId: config?.clientId ?? '',
    discoveryPrefix: config?.discoveryPrefix || DEFAULT_DISCOVERY_PREFIX,
    haDiscovery: config?.haDiscovery !== false,
    // As the Hub reads a value it does not know.
    commandRole: config?.commandRole === 'user' ? 'user' : 'admin',
    tls: config?.tls ?? false,
    tlsVerify: config?.tlsVerify ?? 'verify',
    tlsCa: config?.tlsCa?.trim() ?? '',
  };
}

/** Turns TLS on or off, and proposes its usual port unless another one was typed. */
export function setTls(form: MqttForm, tls: boolean): void {
  form.tls = tls;
  if (form.port === (tls ? DEFAULT_PORT : DEFAULT_TLS_PORT)) {
    form.port = tls ? DEFAULT_TLS_PORT : DEFAULT_PORT;
  }
}

/** What someone who can publish to the broker can do to the Hub, and how to keep others out. */
export function mqttTrustHint({ commandRole, tls }: MqttForm): string {
  if (commandRole === 'user') return t(tls ? 'mqtt.trust_hint_user_tls' : 'mqtt.trust_hint_user');
  return t(tls ? 'mqtt.trust_hint_tls' : 'mqtt.trust_hint');
}

/** The broker's state from `GET /api/mqtt-status`, until the Hub pushes an `mqtt_status`. */
export function mqttStatusOf(response: MqttStatusResponse): MqttStatus {
  const { enabled, haDiscovery } = mqttForm(response.config);
  return { ...response, enabled, haDiscovery };
}

const TEXT_FIELDS = [
  'host',
  'username',
  'baseTopic',
  'clientId',
  'discoveryPrefix',
  'tlsCa',
] as const;

/**
 * What a save sends: the fields that differ from what the Hub stored, since a field left out
 * keeps its value, and a typed password. An empty password is never sent: it would keep the
 * stored one anyway. An empty user name removes the stored password with it.
 */
export function mqttChanges(form: MqttForm, saved: MqttForm): MqttSaveRequest {
  const change: MqttSaveRequest = {};
  if (form.enabled !== saved.enabled) change.enabled = form.enabled;
  if (form.port !== saved.port) change.port = form.port;
  if (form.haDiscovery !== saved.haDiscovery) change.haDiscovery = form.haDiscovery;
  if (form.commandRole !== saved.commandRole) change.commandRole = form.commandRole;
  if (form.tls !== saved.tls) change.tls = form.tls;
  if (form.tlsVerify !== saved.tlsVerify) change.tlsVerify = form.tlsVerify;
  for (const field of TEXT_FIELDS) {
    const value = form[field].trim();
    // The Hub ignores an empty client id and keeps the stored one (or makes one): not a change.
    if (value !== saved[field] && (value || field !== 'clientId')) change[field] = value;
  }
  if (form.password) change.password = form.password;
  return change;
}

// The Hub's buffers (payload/source/hub_mqtt.c): it cuts a longer value.
const MAX_HOST_BYTES = 127;
const MAX_TOPIC_BYTES = 127;
const MAX_PREFIX_BYTES = 63;

const CERTIFICATE = /-----BEGIN CERTIFICATE-----[^-]+-----END CERTIFICATE-----/;

/** A topic the Hub publishes under: no wildcard, no empty level. */
const TOPIC = /^[^#+/\s]+(\/[^#+/\s]+)*$/;

/** The problem of each field the Hub would refuse, cut or ignore, as a message key. */
export function mqttErrors(form: MqttForm): Partial<Record<MqttField, MessageKey>> {
  const errors: Partial<Record<MqttField, MessageKey>> = {};
  const host = form.host.trim();
  if (form.enabled && !host) errors.host = 'mqtt.error_host_empty';
  else if (byteLength(host) > MAX_HOST_BYTES || /\s/.test(host)) errors.host = 'mqtt.error_host';
  if (!Number.isInteger(form.port) || form.port < 1 || form.port > 65535) {
    errors.port = 'mqtt.error_port';
  }
  const base = form.baseTopic.trim();
  if (!TOPIC.test(base) || byteLength(base) > MAX_TOPIC_BYTES)
    errors.baseTopic = 'mqtt.error_topic';
  const prefix = form.discoveryPrefix.trim();
  if (!TOPIC.test(prefix) || byteLength(prefix) > MAX_PREFIX_BYTES) {
    errors.discoveryPrefix = 'mqtt.error_topic';
  }
  if (/\s/.test(form.clientId.trim())) errors.clientId = 'mqtt.error_client_id';
  if (form.tls && form.tlsVerify === 'ca') {
    if (form.tlsCa.includes('PRIVATE KEY-----')) errors.tlsCa = 'mqtt.error_ca_key';
    else if (!CERTIFICATE.test(form.tlsCa)) errors.tlsCa = 'mqtt.error_ca';
  }
  return errors;
}

const FAILURES: Record<string, MessageKey> = {
  unresolved: 'mqtt.fail_unresolved',
  refused: 'mqtt.fail_refused',
  timeout: 'mqtt.fail_timeout',
  no_mqtt: 'mqtt.fail_no_mqtt',
  login: 'mqtt.fail_login',
  not_tls: 'mqtt.fail_not_tls',
  tls_version: 'mqtt.fail_tls_version',
  cert_untrusted: 'mqtt.fail_cert_untrusted',
  cert_expired: 'mqtt.fail_cert_expired',
  cert_name: 'mqtt.fail_cert_name',
  clock: 'mqtt.fail_clock',
  ca_file: 'mqtt.error_ca',
};

/** Why the Hub cannot reach the broker; the Hub's own text for a code without one here. */
export function mqttFailure(status: MqttStatus | null): string {
  if (!status?.enabled || status.connected || !status.error) return '';
  const key = FAILURES[status.error];
  return key ? t(key) : (status.errorMessage ?? status.error);
}
