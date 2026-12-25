import { describe, expect, it } from 'vitest';
import {
  cleanTopicPrefix,
  DEFAULT_BROKER_URL,
  mqttProviderPreset,
  validateMeshSettings,
  validateMqttGateway,
  validateBrokerCredentials,
  validateWifiCredentials,
  wifiCommand,
} from '../lib/validation';

describe('broker defaults', () => {
  it('uses the same broker host as the default gateway', () => {
    expect(DEFAULT_BROKER_URL).toBe('wss://broker.emqx.io:8084/mqtt');
  });

  it('accepts both optional broker credentials or neither', () => {
    expect(validateBrokerCredentials('', '')).toEqual({ ok: true });
    expect(validateBrokerCredentials('demo-user', 'demo-password')).toEqual({ ok: true });
    expect(validateBrokerCredentials('demo-user', '')).toMatchObject({ ok: false });
  });

  it('maps provider presets to their public websocket endpoint', () => {
    expect(mqttProviderPreset('emqx')).toEqual({ label: 'EMQX', url: 'wss://broker.emqx.io:8084/mqtt' });
    expect(mqttProviderPreset('mosquitto')).toEqual({ label: 'Mosquitto', url: 'wss://test.mosquitto.org:8081' });
  });
});

describe('topic prefix', () => {
  it('removes leading/trailing slashes and falls back to the default', () => {
    expect(cleanTopicPrefix('/sensor/lab/')).toBe('sensor/lab');
    expect(cleanTopicPrefix('  ')).toBe('unesa/ussc/sensor');
  });
});

describe('Wi-Fi validation', () => {
  it('accepts a token-safe personal network', () => {
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab-Solar', password: 'secret' })).toEqual({ ok: true });
  });

  it('accepts spaced SSID and WPA2 password, quoting serial arguments', () => {
    const credentials = { auth: 'psk' as const, ssid: 'Lab Solar', password: 'two words here' };
    expect(validateWifiCredentials(credentials)).toEqual({ ok: true });
    expect(wifiCommand(credentials)).toBe('wifi set "Lab Solar" "two words here"');
  });

  it('accepts spaced enterprise SSID, username, password, and identity', () => {
    const credentials = {
      auth: 'enterprise' as const,
      ssid: 'Campus Guest WiFi',
      username: 'Seto Name',
      password: 'secret phrase',
      identity: 'Outer Identity',
    };
    expect(validateWifiCredentials(credentials)).toEqual({ ok: true });
    expect(wifiCommand(credentials)).toBe('wifi enterprise "Campus Guest WiFi" "Seto Name" "secret phrase" "Outer Identity"');
  });

  it('rejects control characters and unsupported quote or slash escaping', () => {
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab', password: 'se\ncret' }).ok).toBe(false);
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab', password: 'say "hi"' }).ok).toBe(false);
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab', password: 'a\\b' }).ok).toBe(false);
  });

  it('requires an enterprise username', () => {
    expect(validateWifiCredentials({ auth: 'enterprise', ssid: 'eduroam', username: '', password: 'secret' }).ok).toBe(false);
  });
});

describe('mesh validation', () => {
  it('accepts the documented ranges', () => {
    expect(validateMeshSettings({ channel: 6, sensorMs: 300000, beaconMs: 1000 })).toEqual({ ok: true });
  });

  it('rejects out-of-range channel or interval', () => {
    expect(validateMeshSettings({ channel: 14, sensorMs: 300000, beaconMs: 1000 }).ok).toBe(false);
    expect(validateMeshSettings({ channel: 1, sensorMs: 100, beaconMs: 1000 }).ok).toBe(false);
  });
});

describe('gateway MQTT validation', () => {
  const valid = {
    host: 'test.mosquitto.org',
    port: '1883',
    transport: 'tcp' as const,
    wsPath: '/mqtt',
    wsTls: 'on' as const,
    username: '',
    password: '',
    topicPrefix: 'unesa/ussc/sensor',
  };

  it('accepts a valid TCP configuration', () => {
    expect(validateMqttGateway(valid)).toEqual({ ok: true });
  });

  it('rejects half credentials and invalid WebSocket paths', () => {
    expect(validateMqttGateway({ ...valid, username: 'user' }).ok).toBe(false);
    expect(validateMqttGateway({ ...valid, transport: 'websocket', wsPath: 'mqtt' }).ok).toBe(false);
  });
});
