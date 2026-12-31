import { describe, expect, it } from 'vitest';
import { mqttStatusResponseFixture } from '../../../test/fixtures/mqttStatus';
import {
  mqttChanges,
  mqttErrors,
  mqttForm,
  mqttStatusOf,
  mqttTrustHint,
  setTls,
} from './mqtt-form';

const saved = mqttForm(mqttStatusResponseFixture.config);

describe('mqttForm', () => {
  it('fills what a first configuration lacks with the Hub’s defaults', () => {
    expect(mqttForm(undefined)).toEqual({
      enabled: false,
      host: '',
      port: 1883,
      username: '',
      password: '',
      baseTopic: 'harmony/hub',
      clientId: '',
      discoveryPrefix: 'homeassistant',
      haDiscovery: true,
      commandRole: 'admin',
      tls: false,
      tlsVerify: 'verify',
      tlsCa: '',
    });
  });
});

describe('commandRole', () => {
  it('is admin unless the Hub stores user, and is sent when it changes', () => {
    const user = mqttForm({ ...mqttStatusResponseFixture.config, commandRole: 'user' });
    expect(user.commandRole).toBe('user');
    expect(mqttForm({ commandRole: 'operator' as 'admin' }).commandRole).toBe('admin');
    expect(mqttChanges(user, saved)).toEqual({ commandRole: 'user' });
    expect(mqttChanges(saved, user)).toEqual({ commandRole: 'admin' });
  });

  it('says who controls what for each role, with and without TLS', () => {
    const user = { ...saved, commandRole: 'user' as const };
    expect(mqttTrustHint(saved)).toMatch(/controls the Hub.*not encrypted/);
    expect(mqttTrustHint({ ...saved, tls: true })).toMatch(/controls the Hub: give accounts/);
    expect(mqttTrustHint(user)).toMatch(/can use the devices and activities.*not encrypted/);
    expect(mqttTrustHint({ ...user, tls: true })).toMatch(/devices and activities: give accounts/);
  });
});

describe('mqttStatusOf', () => {
  it('reads the switches from the stored settings, where the Hub answers them', () => {
    const config = { ...mqttStatusResponseFixture.config, enabled: true, haDiscovery: false };
    expect(mqttStatusOf({ ...mqttStatusResponseFixture, connected: false, config })).toEqual(
      expect.objectContaining({ connected: false, enabled: true, haDiscovery: false }),
    );
    expect(mqttStatusOf({ ...mqttStatusResponseFixture, config: undefined })).toEqual(
      expect.objectContaining({ enabled: false, haDiscovery: true }),
    );
  });
});

describe('mqttChanges', () => {
  it('sends only what differs, trimmed, and nothing for an untouched form', () => {
    expect(mqttChanges({ ...saved }, saved)).toEqual({});
    expect(
      mqttChanges({ ...saved, host: ' broker.lan ', port: 8883, haDiscovery: false }, saved),
    ).toEqual({ host: 'broker.lan', port: 8883, haDiscovery: false });
  });

  it('sends a typed password only: an empty one keeps the stored secret', () => {
    expect(mqttChanges({ ...saved, password: 's3cret' }, saved)).toEqual({ password: 's3cret' });
    expect(mqttChanges({ ...saved, password: '' }, saved)).not.toHaveProperty('password');
  });

  it('sends an emptied user name, which removes the password, but never an empty client id', () => {
    expect(mqttChanges({ ...saved, username: '' }, saved)).toEqual({ username: '' });
    expect(mqttChanges({ ...saved, clientId: '' }, saved)).toEqual({});
  });
});

describe('mqttErrors', () => {
  it('accepts the stored settings', () => {
    expect(mqttErrors(saved)).toEqual({});
  });

  it('refuses what the Hub would ignore, cut or not connect with', () => {
    expect(mqttErrors({ ...saved, host: '' }).host).toBe('mqtt.error_host_empty');
    expect(mqttErrors({ ...saved, host: '', enabled: false })).toEqual({});
    expect(mqttErrors({ ...saved, host: 'my broker' }).host).toBe('mqtt.error_host');
    expect(mqttErrors({ ...saved, port: 0 }).port).toBe('mqtt.error_port');
    expect(mqttErrors({ ...saved, port: 1.5 }).port).toBe('mqtt.error_port');
    expect(mqttErrors({ ...saved, baseTopic: 'harmony/#' }).baseTopic).toBe('mqtt.error_topic');
    expect(mqttErrors({ ...saved, baseTopic: 'harmony//hub' }).baseTopic).toBe('mqtt.error_topic');
    expect(mqttErrors({ ...saved, baseTopic: '' }).baseTopic).toBe('mqtt.error_topic');
    expect(mqttErrors({ ...saved, discoveryPrefix: 'home assistant' }).discoveryPrefix).toBe(
      'mqtt.error_topic',
    );
    expect(mqttErrors({ ...saved, clientId: 'two words' }).clientId).toBe('mqtt.error_client_id');
  });
});

describe('TLS', () => {
  it('proposes the usual port and keeps one that was typed', () => {
    const form = { ...saved };
    setTls(form, true);
    expect(form).toMatchObject({ tls: true, port: 8883 });
    setTls(form, false);
    expect(form.port).toBe(1883);

    form.port = 18883;
    setTls(form, true);
    expect(form.port).toBe(18883);
  });

  it('takes a certificate and no private key, only for its own check', () => {
    const block = (kind: string) => `-----BEGIN ${kind}-----\nMIIB\n-----END ${kind}-----\n`;
    const own = { ...saved, tls: true, tlsVerify: 'ca' as const };
    expect(mqttErrors({ ...own, tlsCa: block('CERTIFICATE') })).toEqual({});
    expect(mqttErrors({ ...own, tlsCa: '' })).toEqual({ tlsCa: 'mqtt.error_ca' });
    expect(mqttErrors({ ...own, tlsCa: block('CERTIFICATE') + block('PRIVATE KEY') })).toEqual({
      tlsCa: 'mqtt.error_ca_key',
    });
    expect(mqttErrors({ ...own, tlsVerify: 'verify', tlsCa: 'x' })).toEqual({});
  });
});
