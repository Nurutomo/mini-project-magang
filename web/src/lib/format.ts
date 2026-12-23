export function formatNumber(value: number | null | undefined, decimals: number): string {
  return Number.isFinite(value)
    ? (value as number).toLocaleString('id-ID', {
        minimumFractionDigits: decimals,
        maximumFractionDigits: decimals,
      })
    : '—';
}

export function formatRowValue(value: number | null, decimals = 2): string {
  return value === null || !Number.isFinite(value)
    ? '—'
    : value.toLocaleString('id-ID', { minimumFractionDigits: decimals, maximumFractionDigits: decimals });
}

export function formatClock(time: number | undefined): string {
  return time ? new Date(time).toLocaleTimeString('id-ID') : '—';
}

export function formatAgo(now: number, then: number): string {
  return `${Math.max(0, Math.floor((now - then) / 1000))} dtk lalu`;
}
