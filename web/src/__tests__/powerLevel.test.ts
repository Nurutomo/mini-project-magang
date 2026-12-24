import { describe, expect, it } from 'vitest';
import { batteryPercentage, solarPercentage } from '../lib/powerLevel';

describe('power level indicators', () => {
  it('maps battery voltage from 3.2 V to 0% and 4.2 V to 100%', () => {
    expect(batteryPercentage(3.2)).toBe(0);
    expect(batteryPercentage(4.2)).toBe(100);
    expect(batteryPercentage(3.7)).toBe(50);
  });

  it('clamps battery values outside the indicated range', () => {
    expect(batteryPercentage(2.9)).toBe(0);
    expect(batteryPercentage(4.3)).toBe(100);
    expect(batteryPercentage(undefined)).toBeNull();
  });

  it('maps solar panel voltage from 3 V to 0% and 5 V to 100%', () => {
    expect(solarPercentage(3)).toBe(0);
    expect(solarPercentage(5)).toBe(100);
    expect(solarPercentage(4)).toBe(50);
  });
});
