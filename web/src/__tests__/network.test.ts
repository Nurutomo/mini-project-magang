import { describe, expect, it } from 'vitest';
import { computeNetworkLayout, median, nodeAngle, rssiToMeters } from '../lib/network';

describe('network reconstruction', () => {
  it('converts RSSI to a clamped path-loss distance', () => {
    expect(rssiToMeters(-59)).toBeCloseTo(1);
    expect(rssiToMeters(-120)).toBe(60);
    expect(rssiToMeters(-19)).toBe(0.5);
    expect(rssiToMeters(-140)).toBe(60);
  });

  it('uses a deterministic angle for each node id', () => {
    expect(nodeAngle('A1B2C3D4E5F6')).toBe(nodeAngle('A1B2C3D4E5F6'));
    expect(nodeAngle('A1B2C3D4E5F6')).toBeGreaterThanOrEqual(0);
    expect(nodeAngle('A1B2C3D4E5F6')).toBeLessThan(Math.PI * 2);
  });

  it('takes the median of RSSI samples', () => {
    expect(median([-70, -50, -60])).toBe(-60);
  });

  it('places measured nodes and adds relay-only nodes near their relay', () => {
    const layout = computeNetworkLayout(
      { A1: [-59], B2: [-65] },
      { C3: 'A1' },
    );

    expect(layout.measured).toHaveLength(2);
    expect(layout.relayOnly).toHaveLength(1);
    expect(layout.positions.get('C3')).toBeDefined();
  });
});
