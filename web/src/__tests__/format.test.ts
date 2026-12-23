import { describe, expect, it } from 'vitest';
import { formatNumber, formatRowValue } from '../lib/format';

describe('measurement formatting', () => {
  it('keeps fixed decimal places for voltage and temperature', () => {
    expect(formatNumber(4, 3)).toBe('4,000');
    expect(formatNumber(5.03, 3)).toBe('5,030');
    expect(formatNumber(31.2, 2)).toBe('31,20');
    expect(formatRowValue(3.95, 3)).toBe('3,950');
    expect(formatRowValue(38.7, 2)).toBe('38,70');
  });

  it('keeps the missing-value placeholder', () => {
    expect(formatNumber(undefined, 3)).toBe('—');
    expect(formatRowValue(null, 2)).toBe('—');
  });
});
