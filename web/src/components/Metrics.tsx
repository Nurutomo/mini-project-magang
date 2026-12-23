import { BatteryMedium, SunMedium, Thermometer, Zap, Cable } from 'lucide-react';
import type { HistoryRow, LatestReadings } from '../lib/telemetry';
import { formatNumber } from '../lib/format';
import { Sparkline, type SparkPoint } from './Sparkline';

function series(
  history: HistoryRow[],
  key: keyof Pick<HistoryRow, 'lux' | 'temp' | 'panel' | 'battery' | 'panelVoltage'>,
): SparkPoint[] {
  return history
    .flatMap((row) => {
      const value = row[key];
      return value !== null && Number.isFinite(value) ? [{ time: row.time, value }] : [];
    })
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
        <Sparkline points={series(history, 'lux')} label="Intensitas cahaya" unit="lx" decimals={1} />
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
          <span>{formatNumber(latest.temp?.value, 2)}</span>
          <span className="metric-unit">°C</span>
        </div>
        <Sparkline points={series(history, 'temp')} label="Suhu baterai" unit="°C" decimals={2} tone="solar" />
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
          <span>{formatNumber(latest.panel?.value, 2)}</span>
          <span className="metric-unit">°C</span>
        </div>
        <Sparkline points={series(history, 'panel')} label="Suhu panel surya" unit="°C" decimals={2} tone="solar" />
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
          <span>{formatNumber(latest.battery?.value, 3)}</span>
          <span className="metric-unit">V</span>
        </div>
        <Sparkline points={series(history, 'battery')} label="Tegangan baterai" unit="V" decimals={3} />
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
          <span>{formatNumber(latest.panelVoltage?.value, 3)}</span>
          <span className="metric-unit">V</span>
        </div>
        <Sparkline points={series(history, 'panelVoltage')} label="Tegangan panel surya" unit="V" decimals={3} tone="solar" />
        <p className="metric-foot">{panelVoltageStatus(latest.panelVoltage)}</p>
      </article>
    </section>
  );
}
