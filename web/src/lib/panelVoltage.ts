const ADC_SAFE_MAX_MV = 2800;

export function panelVoltageMeasurement(
  adcMillivolts: number,
  dividerRatio: number,
  maxInputVolts = 6,
): { value: number | null; valid: boolean } {
  if (
    !Number.isFinite(adcMillivolts) ||
    !Number.isFinite(dividerRatio) ||
    !Number.isFinite(maxInputVolts) ||
    adcMillivolts <= 0 ||
    adcMillivolts >= ADC_SAFE_MAX_MV ||
    dividerRatio <= 1 ||
    maxInputVolts <= 0
  ) {
    return { value: null, valid: false };
  }

  const value = (adcMillivolts * dividerRatio) / 1000;
  if (value <= 0.1 || value > maxInputVolts) return { value: null, valid: false };
  return { value: Math.round(value * 100) / 100, valid: true };
}
