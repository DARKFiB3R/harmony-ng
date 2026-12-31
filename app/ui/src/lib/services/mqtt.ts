import { HubError, type HubHttpClient } from './http';
import type { MqttCommandRole, MqttSaveRequest, MqttStatusResponse } from './types';

type MqttHttp = Pick<HubHttpClient, 'get' | 'post'>;

/** The broker connection and the stored settings, without the password (docs/API.md 8.1). */
export function getMqttStatus(http: MqttHttp): Promise<MqttStatusResponse> {
  return http.get<MqttStatusResponse>('/api/mqtt-status');
}

/** The client reconnects with the new settings; their state comes back as `mqtt_status`. */
export function saveMqtt(http: MqttHttp, request: MqttSaveRequest): Promise<unknown> {
  return http.post('/api/mqtt-save', request);
}

/**
 * Asks the Hub to publish its Home Assistant discovery entities and retained state again. The Hub
 * does that on `<base>/sync`, which it subscribes to: it publishes there itself and the broker
 * hands the message back (docs/API.md 1.10 `mqtt_publish`, 8.1). The answer is `ok` even when
 * MQTT is off, so the caller checks the connection first. With the `user` role the Hub refuses that
 * topic: a save that changes nothing makes it connect again, and it publishes them then.
 */
export function requestRediscovery(
  http: MqttHttp,
  baseTopic: string,
  commandRole?: MqttCommandRole,
): Promise<unknown> {
  if (commandRole === 'user') return saveMqtt(http, {});
  return http.post('/api/system-action', {
    action: 'mqtt_publish',
    topic: `${baseTopic}/sync`,
    payload: 'PRESS',
  });
}

/** One publish or pulse test of a device's MQTT command, saved or not (docs/API.md 3.8). */
export interface MqttPulse {
  readonly deviceId: string;
  readonly commandId?: string;
  /** What `{device}` stands for: the device's name, as its commands publish it (8.1). */
  readonly device: string;
  readonly command: string;
  /** Optional topic template override. */
  readonly topic?: string;
  /** Optional payload override (empty string is a valid zero-byte payload). */
  readonly payload?: string;
  /** Optional off payload for pulse mode. */
  readonly offPayload?: string;
  /** Optional mode override. */
  readonly mode?: 'publish' | 'pulse';
  /** The route's own default is 1000 ms, not the device's `mqttPulseMs`. */
  readonly pulseMs?: number;
  readonly qos?: 0 | 1;
  readonly retain?: boolean;
}

/**
 * Publishes `"1"` on the pulse's topic, then `"0"`, as a command of an MQTT device does, and
 * resolves to the topic it went to. Rejects with `503` while the broker is not connected.
 */
export async function testMqttPulse(
  http: Pick<HubHttpClient, 'post'>,
  pulse: MqttPulse,
): Promise<string> {
  const reply = await http.post<{ ok?: boolean; topic?: string } | null>(
    '/api/device-mqtt-test',
    pulse,
  );
  if (reply?.ok === false) {
    throw new HubError('http', 'The Hub did not publish the pulse', { status: 200, data: reply });
  }
  return reply?.topic ?? '';
}
