import { useId } from 'react';
import { BatteryMedium, SunMedium, Thermometer, Zap, Cable } from 'lucide-react';
import type { HistoryRow, LatestReadings } from '../lib/telemetry';
import { formatNumber } from '../lib/format';

function Sparkline({ values, label }: { values: number[]; label: string }) {
  const id = useId().replace(/:/g, '');
  if (values.length < 2) {
    return <div className="sparkline sparkline-empty" aria-hidden="true" />;
  }

  const width = 240;
  const height = 54;
  const padding = 4;
  const min = Math.min(...values);
  const max = Math.max(...values);
  const span = max - min || 1;
  const points = values.map((value, index) => {
    const x = padding + (index / (values.length - 1)) * (width - padding * 2);
    const y = height - padding - ((value - min) / span) * (height - padding * 2);
    return [x, y] as const;
  });
  const line = points.map(([x, y], index) => `${index === 0 ? 'M' : 'L'}${x.toFixed(1)} ${y.toFixed(1)}`).join(' ');
  const area = `${line} L${points.at(-1)?.[0] ?? width} ${height - padding} L${points[0][0]} ${height - padding} Z`;

  return (
    <svg
      className="sparkline"
      viewBox={`0 0 ${width} ${height}`}
      role="img"
      aria-label={`${label}, ${values.length} sampel terakhir`}
      preserveAspectRatio="none"
    >
      <defs>
        <linearGradient id={`spark-${id}`} x1="0" y1="0" x2="0" y2="1">
          <stop offset="0%" stopColor="var(--accent)" stopOpacity="0.3" />
          <stop offset="100%" stopColor="var(--accent)" stopOpacity="0" />
        </linearGradient>
      </defs>
      <path d={area} fill={`url(#spark-${id})`} />
      <path d={line} className="sparkline-line" />
    </svg>
  );
}

function series(history: HistoryRow[], key: keyof Pick<HistoryRow, 'lux' | 'temp' | 'panel' | 'battery' | 'panelVoltage'>) {
  return history
    .map((row) => row[key])
    .filter((value): value is number => value !== null && Number.isFinite(value))
    .slice(-32);
}

export function panelVoltageStatus(reading: LatestReadings['panelVoltage']): string {
  return reading ? `${reading.node} · pembagi 10 kΩ / 10 kΩ` : 'Belum ada pembacaan; cek Voc panel dan divider';
}

export function Metrics({ latest, history }: { latest: LatestReadings; history: HistoryRow[] }) {
  return (
    <section className="metrics" aria-label="Ringkasan pengukuran">
      <article className="metric-card metric-lead">
        <div className="metric-sun" aria-hidden="true" />
        <div className="metric-top">
          <span className="metric-label">Intensitas cahaya</span>
          <span className="metric-icon">
            <SunMedium size={19} aria-hidden="true" />
          </span>
        </div>
        <div className="metric-value">
          <span>{formatNumber(latest.lux?.value, 1)}</span>
          <span className="metric-unit">lx</span>
        </div>
        <Sparkline values={series(history, 'lux')} label="Intensitas cahaya" />
        <p className="metric-foot">
          BH1750 · {latest.lux ? `${latest.lux.node} · sequence ${latest.lux.sequence ?? '—'}` : 'belum ada pembacaan'}
        </p>
      </article>

      <article className="metric-card">
        <div className="metric-top">
          <span className="metric-label">Suhu baterai</span>
          <span className="metric-icon metric-icon-warm">
            <Thermometer size={18} aria-hidden="true" />
          </span>
        </div>
        <div className="metric-value">
          <span>{formatNumber(latest.temp?.value, 1)}</span>
          <span className="metric-unit">°C</span>
        </div>
        <Sparkline values={series(history, 'temp')} label="Suhu baterai" />
        <p className="metric-foot">
          NTC 10 kΩ · {latest.temp ? latest.temp.node : 'belum ada pembacaan'}
        </p>
      </article>

      <article className="metric-card">
        <div className="metric-top">
          <span className="metric-label">Suhu panel surya</span>
          <span className="metric-icon metric-icon-solar">
            <Zap size={18} aria-hidden="true" />
          </span>
        </div>
        <div className="metric-value">
          <span>{formatNumber(latest.panel?.value, 1)}</span>
          <span className="metric-unit">°C</span>
        </div>
        <Sparkline values={series(history, 'panel')} label="Suhu panel surya" />
        <p className="metric-foot">
          NTC 10 kΩ · {latest.panel ? latest.panel.node : 'belum ada pembacaan'}
        </p>
      </article>

      <article className="metric-card">
        <div className="metric-top">
          <span className="metric-label">Tegangan baterai</span>
          <span className="metric-icon metric-icon-cool">
            <BatteryMedium size={18} aria-hidden="true" />
          </span>
        </div>
        <div className="metric-value">
          <span>{formatNumber(latest.battery?.value, 2)}</span>
          <span className="metric-unit">V</span>
        </div>
        <Sparkline values={series(history, 'battery')} label="Tegangan baterai" />
        <p className="metric-foot">
          {latest.battery ? `${latest.battery.node} · tegangan terukur` : 'Pembacaan divider opsional'}
        </p>
      </article>

      <article className="metric-card">
        <div className="metric-top">
          <span className="metric-label">Tegangan panel surya</span>
          <span className="metric-icon metric-icon-solar">
            <Cable size={18} aria-hidden="true" />
          </span>
        </div>
        <div className="metric-value">
          <span>{formatNumber(latest.panelVoltage?.value, 2)}</span>
          <span className="metric-unit">V</span>
        </div>
        <Sparkline values={series(history, 'panelVoltage')} label="Tegangan panel surya" />
        <p className="metric-foot">{panelVoltageStatus(latest.panelVoltage)}</p>
      </article>
    </section>
  );
}
