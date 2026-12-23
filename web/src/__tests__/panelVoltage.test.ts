import { describe, expect, it } from 'vitest';
import { parseGatewayLine, parseMqttMessage } from '../lib/telemetry';
import { panelVoltageMeasurement } from '../lib/panelVoltage';
import { panelVoltageStatus } from '../components/Metrics';

describe('panel voltage telemetry', () => {
  it('converts ADC millivolts through the equal 10k/10k divider', () => {
    expect(panelVoltageMeasurement(2500, 2)).toEqual({ value: 5, valid: true });
  });

  it('marks near-limit ADC readings as invalid instead of clipping them', () => {
    expect(panelVoltageMeasurement(2800, 2)).toEqual({ value: null, valid: false });
  });

  it('rejects readings outside plausible sensor and panel bounds', () => {
    expect(panelVoltageMeasurement(0, 2)).toEqual({ value: null, valid: false });
    expect(panelVoltageMeasurement(2500, 0)).toEqual({ value: null, valid: false });
    expect(panelVoltageMeasurement(2200, 2, 4.2).valid).toBe(false);
  });

  it('explains when panel voltage is unavailable instead of presenting zero', () => {
    expect(panelVoltageStatus(undefined)).toContain('Belum ada pembacaan');
  });

  it('reads panel voltage from MQTT field pv', () => {
    const parsed = parseMqttMessage(
      'unesa/ussc/sensor/A1B2C3D4E5F6/state',
      JSON.stringify({ pv: 5.03, bv: 3.91 }),
    );
    expect(parsed?.fields.panelVoltage).toBe(5.03);
  });

  it('reads panel voltage from a gateway serial line', () => {
    const parsed = parseGatewayLine(
      '[gateway] received node=node-a1b2c3d4e5f6 seq=8 from=node-a1b2c3d4e5f6 rssi=-54 dBm hop=0 ttl=3 battery=3.95 V panel_voltage=5.03 V',
    );
    expect(parsed?.fields.panelVoltage).toBe(5.03);
  });
});
