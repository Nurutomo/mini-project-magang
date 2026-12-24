import { describe, expect, it } from 'vitest';
import {
  cleanTopicPrefix,
  DEFAULT_BROKER_URL,
  validateMeshSettings,
  validateMqttGateway,
  validateWifiCredentials,
} from '../lib/validation';

describe('broker defaults', () => {
  it('uses the same broker host as the default gateway', () => {
    expect(DEFAULT_BROKER_URL).toBe('wss://test.mosquitto.org:8081');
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

  it('requires no spaces or line breaks in serial credentials', () => {
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab Solar', password: 'secret' }).ok).toBe(false);
    expect(validateWifiCredentials({ auth: 'psk', ssid: 'Lab', password: 'se\ncret' }).ok).toBe(false);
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
