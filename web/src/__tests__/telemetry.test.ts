import { describe, expect, it } from 'vitest';
import { createReadingDeduper, parseGatewayLine, parseMqttMessage } from '../lib/telemetry';

describe('parseMqttMessage', () => {
  it('accepts a state topic and reads short field names', () => {
    const parsed = parseMqttMessage(
      'unesa/ussc/sensor/A1B2C3D4E5F6/state',
      JSON.stringify({ lx: 245.5, tc: 31.2, ptc: 38.7, bv: 3.91, pv: 5.03, s: 3, h: 1, r: -52, node: 'node-A1B2C3D4E5F6' }),
    );

    expect(parsed?.sourceId).toBe('A1B2C3D4E5F6');
    expect(parsed?.fields).toEqual({ lux: 245.5, temp: 31.2, panel: 38.7, battery: 3.91, panelVoltage: 5.03 });
    expect(parsed?.sequence).toBe(3);
  });

  it('accepts long field names and falls back to the topic node id', () => {
    const parsed = parseMqttMessage(
      'sensor/ABCDEF123456/state',
      JSON.stringify({ lux_lx: 12, battery_temp_c: 20.5, battery_v: 4.1, panel_temp_c: 25, panel_voltage_v: 5.12 }),
    );

    expect(parsed?.sourceId).toBe('ABCDEF123456');
    expect(parsed?.fields).toEqual({ lux: 12, temp: 20.5, battery: 4.1, panel: 25, panelVoltage: 5.12 });
  });

  it('rejects malformed topic ids, JSON, and non-numeric measurements', () => {
    expect(parseMqttMessage('sensor/not-a-mac/state', '{}')).toBeNull();
    expect(parseMqttMessage('sensor/A1B2C3D4E5F6/state', 'not json')).toBeNull();
    expect(parseMqttMessage('sensor/A1B2C3D4E5F6/state', JSON.stringify({ lx: '42' }))).toBeNull();
  });
});

describe('parseGatewayLine', () => {
  it('extracts telemetry and radio metadata from a gateway log line', () => {
    const parsed = parseGatewayLine(
      '[gateway] received node=node-a1b2c3d4e5f6 seq=8 from=node-ffeeddccbbaa rssi=-54 dBm hop=1 ttl=4 lux=321.5 lx battery_temp=30.1 C panel_temp=41.2 C battery=3.95 V panel_voltage=5.03 V',
    );

    expect(parsed?.sourceId).toBe('A1B2C3D4E5F6');
    expect(parsed?.transmitterId).toBe('FFEEDDCCBBAA');
    expect(parsed?.data).toMatchObject({ s: 8, h: 1, r: -54, lx: 321.5, tc: 30.1, ptc: 41.2, bv: 3.95, pv: 5.03 });
  });

  it('ignores unrelated lines', () => {
    expect(parseGatewayLine('[gateway] window open')).toBeNull();
  });
});

describe('createReadingDeduper', () => {
  it('rejects a repeated node+sequence within five seconds', () => {
    const isDuplicate = createReadingDeduper();
    expect(isDuplicate('A1:7', 1000)).toBe(false);
    expect(isDuplicate('A1:7', 5999)).toBe(true);
    expect(isDuplicate('A1:7', 6000)).toBe(false);
  });

  it('accepts readings without a sequence number', () => {
    const isDuplicate = createReadingDeduper();
    expect(isDuplicate('', 1000)).toBe(false);
    expect(isDuplicate('', 1001)).toBe(false);
  });
});
