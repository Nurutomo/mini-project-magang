import { useEffect, useState } from 'react';
import { RadioTower, Satellite } from 'lucide-react';
import type { NodeReading } from '../lib/telemetry';
import { formatAgo } from '../lib/format';

export function NodeList({ nodes }: { nodes: Record<string, NodeReading> }) {
  const sorted = Object.values(nodes).sort((a, b) => b.received - a.received);
  const [now, setNow] = useState(() => Date.now());

  useEffect(() => {
    if (sorted.length === 0) return;
    const timer = window.setInterval(() => setNow(Date.now()), 1000);
    return () => window.clearInterval(timer);
  }, [sorted.length]);

  return (
    <section className="panel nodes-panel" aria-labelledby="nodes-heading">
      <div className="section-head">
        <span className="section-kicker">
          <Satellite size={15} aria-hidden="true" />
          Jaringan aktif
        </span>
        <h2 id="nodes-heading">Node sensor</h2>
        <span className="section-meta">{sorted.length} node</span>
      </div>

      <div className="node-list">
        {sorted.length === 0 ? (
          <p className="muted-copy">Belum ada paket diterima.</p>
        ) : (
          sorted.map((node) => (
            <article className="node-row" key={node.id}>
              <div>
                <span className="node-id">{node.id}</span>
                <small>
                  seq {node.sequence ?? '—'} · {node.hop ?? 0} hop
                  {node.relayed ? ' · relay' : ''}
                  {node.transmitter && node.transmitter !== node.id ? ` · via ${node.transmitter}` : ''}
                </small>
              </div>
              <div className="node-reading">
                <strong>
                  {Number.isFinite(node.lux_lx)
                    ? `${(node.lux_lx as number).toLocaleString('id-ID', { maximumFractionDigits: 1 })} lx`
                    : '—'}
                </strong>
                <small>{formatAgo(now, node.received)}</small>
              </div>
            </article>
          ))
        )}
      </div>

      <div className="note">
        <RadioTower size={16} aria-hidden="true" />
        <p>
          Pembacaan lux bergantung pada jenis sensor dan kalibrasi yang dipasang. Data ini untuk evaluasi
          prototipe, bukan alat ukur tersertifikasi. Kedua NTC memakai asumsi beta 3950 K yang perlu
          dicocokkan dengan datasheet.
        </p>
      </div>
    </section>
  );
}
