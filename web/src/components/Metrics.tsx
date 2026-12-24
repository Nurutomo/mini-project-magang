import { BatteryMedium, SunMedium, Thermometer, Zap, Cable, Sun } from 'lucide-react';
import type { HistoryRow, LatestReadings } from '../lib/telemetry';
import { formatNumber } from '../lib/format';
import { Sparkline, type SparkPoint } from './Sparkline';
import { batteryPercentage, solarPercentage } from '../lib/powerLevel';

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
        <div className="power-level" role="img" aria-label={latest.battery ? `Skala tegangan baterai ${batteryPercentage(latest.battery.value)} persen, ${formatNumber(latest.battery.value, 3)} volt` : 'Tegangan baterai belum tersedia'}>
          <BatteryMedium className="power-level-icon" size={24} aria-hidden="true" />
          <div className="power-level-track"><span className="power-level-fill" style={{ width: `${batteryPercentage(latest.battery?.value) ?? 0}%` }} /></div>
          <strong>{batteryPercentage(latest.battery?.value) === null ? '—' : `≈${batteryPercentage(latest.battery?.value)}%`}</strong>
        </div>
        <Sparkline points={series(history, 'battery')} label="Tegangan baterai" unit="V" decimals={3} />
        <p className="metric-foot">
          {latest.battery ? `${latest.battery.node} · estimasi linear 3,2–4,2 V; bukan state-of-charge terkalibrasi` : 'Pembacaan divider opsional'}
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
        <div className="power-level power-level-solar" role="img" aria-label={latest.panelVoltage ? `Skala tegangan panel ${solarPercentage(latest.panelVoltage.value)} persen, ${formatNumber(latest.panelVoltage.value, 3)} volt` : 'Tegangan panel surya belum tersedia'}>
          <Sun className="power-level-icon" size={24} aria-hidden="true" />
          <div className="power-level-track"><span className="power-level-fill" style={{ width: `${solarPercentage(latest.panelVoltage?.value) ?? 0}%` }} /></div>
          <strong>{solarPercentage(latest.panelVoltage?.value) === null ? '—' : `${solarPercentage(latest.panelVoltage?.value)}%`}</strong>
        </div>
        <Sparkline points={series(history, 'panelVoltage')} label="Tegangan panel surya" unit="V" decimals={3} tone="solar" />
        <p className="metric-foot">{panelVoltageStatus(latest.panelVoltage)} · skala tegangan 3–5 V, bukan daya panel</p>
      </article>
    </section>
  );
}
