import { Activity } from 'lucide-react';
import type { SimState } from '../hooks/useTelemetry';

const FLASH_MS = 2500;

export function DataFlow({ sim, tick }: { sim: SimState; tick: number }) {
  const now = performance.now();
  const fresh = (eventTime: number) => eventTime > 0 && now - eventTime < FLASH_MS;
  const ago = (eventTime: number) => (eventTime ? Math.max(0, Math.round((now - eventTime) / 1000)) : null);

  const received = fresh(sim.received);
  const published = fresh(sim.published);
  const dashboard = fresh(sim.dashboard);
  const flowing = received || published || dashboard;
  const packetLeft = dashboard ? '84%' : published ? '60%' : '30%';

  const stateText = !sim.windowKnown
    ? sim.dashboard
      ? 'Menunggu log serial gateway'
      : 'Menunggu data MQTT / serial gateway'
    : sim.windowOpen
      ? 'Window aktif'
      : 'Window mati';

  const steps = [
    { label: 'window gateway', on: sim.windowKnown && sim.windowOpen },
    { label: 'paket diterima', on: received },
    { label: 'publish MQTT', on: published },
    { label: 'diterima dashboard', on: dashboard },
  ];

  const meta = [
    `window serial ${sim.windowKnown ? (sim.windowOpen ? 'aktif' : 'tutup') : 'belum diketahui'}`,
    `paket diterima ${ago(sim.received) === null ? '—' : `${ago(sim.received)} dtk lalu`}`,
    `publish MQTT ${ago(sim.published) === null ? '—' : `${ago(sim.published)} dtk lalu`}`,
    `data masuk dashboard ${ago(sim.dashboard) === null ? '—' : `${ago(sim.dashboard)} dtk lalu`}`,
  ].join(' · ');

  return (
    <section className="panel flow-panel" aria-labelledby="flow-heading" data-refresh={tick}>
      <div className="section-head">
        <span className="section-kicker">
          <Activity size={15} aria-hidden="true" />
          Observasi
        </span>
        <h2 id="flow-heading">Alur data nyata</h2>
        <span className={`flow-state ${sim.windowOpen ? 'is-active' : ''}`}>{stateText}</span>
      </div>

      <div className={`flow-track ${sim.windowOpen ? 'is-active' : ''}`} aria-hidden="true">
        <span className="flow-endpoint">sensor</span>
        <span className="flow-line" />
        <span className="flow-endpoint">MQTT</span>
        <span
          className="flow-packet"
          style={{ opacity: flowing ? 1 : 0, left: packetLeft }}
        />
      </div>

      <ol className="flow-steps">
        {steps.map((step) => (
          <li key={step.label} className={step.on ? 'is-on' : ''}>
            {step.label}
          </li>
        ))}
      </ol>

      <p className="flow-meta">{meta}</p>
      <p className="muted-copy small">
        Event window berasal dari log gateway via serial; paket/publish dari log gateway atau data MQTT
        live. Tidak ada siklus animasi buatan.
      </p>
    </section>
  );
}
