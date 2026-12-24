function percentage(value: number | undefined, minimum: number, maximum: number): number | null {
  if (value === undefined || !Number.isFinite(value)) return null;
  return Math.round(Math.max(0, Math.min(100, ((value - minimum) / (maximum - minimum)) * 100)));
}

export function batteryPercentage(voltage: number | undefined): number | null {
  return percentage(voltage, 3.2, 4.2);
}

export function solarPercentage(voltage: number | undefined): number | null {
  return percentage(voltage, 3, 5);
}
