import { useId, useMemo } from 'react';
import { Network } from 'lucide-react';
import { computeNetworkLayout, NETWORK_HEIGHT, NETWORK_WIDTH } from '../lib/network';

export function NetworkMap({
  rssi,
  relays,
}: {
  rssi: Record<string, number[]>;
  relays: Record<string, string>;
}) {
  const gradientId = useId().replace(/:/g, '');
  const layout = useMemo(() => computeNetworkLayout(rssi, relays), [rssi, relays]);
  const centerX = NETWORK_WIDTH / 2;
  const centerY = NETWORK_HEIGHT / 2;
  const hasNodes = layout.measured.length > 0 || layout.relayOnly.length > 0;

  return (
    <section className="panel network-panel" aria-labelledby="network-heading">
      <div className="section-head">
        <span className="section-kicker">
          <Network size={15} aria-hidden="true" />
          Live MQTT / serial
        </span>
        <h2 id="network-heading">Jaringan sensor</h2>
        <span className="section-meta">rekonstruksi jarak</span>
      </div>

      <div className="network-stage">
        <svg
          className="network-plot"
          viewBox={`0 0 ${NETWORK_WIDTH} ${NETWORK_HEIGHT}`}
          role="img"
          aria-label="Peta jaringan sensor hasil rekonstruksi jarak dari RSSI"
        >
          <defs>
            <radialGradient id={`net-glow-${gradientId}`} cx="50%" cy="50%" r="50%">
              <stop offset="0%" stopColor="var(--solar)" stopOpacity="0.6" />
              <stop offset="100%" stopColor="var(--solar)" stopOpacity="0" />
            </radialGradient>
            <linearGradient id={`net-link-${gradientId}`} x1="0" y1="0" x2="1" y2="1">
              <stop offset="0%" stopColor="var(--accent)" stopOpacity="0.8" />
              <stop offset="100%" stopColor="var(--accent)" stopOpacity="0.18" />
            </linearGradient>
          </defs>

          <circle cx={centerX} cy={centerY} r="82" className="network-halo" fill={`url(#net-glow-${gradientId})`} />
          <circle cx={centerX} cy={centerY} r="46" className="network-ring" />
          <circle cx={centerX} cy={centerY} r="92" className="network-ring network-ring-faint" />

          {layout.measured.map((node) => {
            const dx = node.x - centerX;
            const dy = node.y - centerY;
            const length = Math.hypot(dx, dy) || 1;
            return (
              <g key={node.id}>
                <line
                  x1={centerX}
                  y1={centerY}
                  x2={node.x}
                  y2={node.y}
                  className="network-link"
                  stroke={`url(#net-link-${gradientId})`}
                />
                <text
                  x={(centerX + node.x) / 2 - (dy / length) * 11}
                  y={(centerY + node.y) / 2 + (dx / length) * 11 + 3}
                  textAnchor="middle"
                  className="network-distance"
                >
                  ≈{node.dist.toFixed(1)} m
                </text>
              </g>
            );
          })}

          <circle cx={centerX} cy={centerY} r="13" className="gateway-dot" />
          <text x={centerX} y={centerY + 4} textAnchor="middle" className="gateway-label">
            GW
          </text>

          {layout.measured.map((node) => {
            const right = Math.cos(node.angle) >= -0.2;
            return (
              <g key={`node-${node.id}`}>
                <title>{`${node.id} · RSSI ${Math.round(node.rssi)} dBm · ≈${node.dist.toFixed(1)} m dari gateway`}</title>
                <circle cx={node.x} cy={node.y} r="12" className="node-hit" />
                <circle cx={node.x} cy={node.y} r="6" className="node-dot" />
                <text
                  x={node.x + Math.cos(node.angle) * 14}
                  y={node.y + Math.sin(node.angle) * 14 + 4}
                  textAnchor={right ? 'start' : 'end'}
                  className="node-label"
                >
                  {node.id.slice(-4)}
                </text>
              </g>
            );
          })}

          {layout.relayOnly.map(({ sourceId, transmitterId, point }) => {
            const base = layout.positions.get(transmitterId);
            if (!base) return null;
            const right = Math.cos(point.angle) >= -0.2;
            return (
              <g key={`relay-${sourceId}`}>
                <title>{`${sourceId} · diterima via relay ${transmitterId} (jarak tidak terukur)`}</title>
                <line
                  x1={base.x}
                  y1={base.y}
                  x2={point.x}
                  y2={point.y}
                  className="network-link network-link-relay"
                />
                <circle cx={point.x} cy={point.y} r="5" className="node-dot node-dot-relay" />
                <text
                  x={point.x + Math.cos(point.angle) * 14}
                  y={point.y + Math.sin(point.angle) * 14 + 4}
                  textAnchor={right ? 'start' : 'end'}
                  className="node-label"
                >
                  {sourceId.slice(-4)}
                </text>
              </g>
            );
          })}

          {!hasNodes ? (
            <text x={centerX} y={centerY + 62} textAnchor="middle" className="network-empty">
              Menunggu data MQTT atau serial gateway…
            </text>
          ) : null}
        </svg>
      </div>

      <div className="network-legend">
        <span>
          <i className="legend-node" aria-hidden="true" />
          node sensor
        </span>
        <span>
          <i className="legend-gateway" aria-hidden="true" />
          gateway (anchor)
        </span>
        <span>
          <i className="legend-link" aria-hidden="true" />
          jarak estimasi RSSI
        </span>
      </div>

      <div className="note">
        <p>
          Hanya jarak node ke gateway yang terukur (estimasi path-loss); sudut antar-node tidak diketahui,
          jadi arah node ditentukan dari ID dan bukan posisi sebenarnya. RSSI belum terkalibrasi dan bisa
          berubah karena dinding, antena, atau tubuh manusia. Data berasal dari field MQTT <code>r</code> atau
          baris serial <code>[gateway] received … rssi=… dBm</code>.
        </p>
      </div>
    </section>
  );
}
