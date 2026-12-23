import { History } from 'lucide-react';
import type { HistoryRow } from '../lib/telemetry';
import { formatRowValue } from '../lib/format';

export function HistoryTable({ history }: { history: HistoryRow[] }) {
  const rows = [...history].reverse();

  return (
    <section className="panel history-panel" aria-labelledby="history-heading">
      <div className="section-head">
        <span className="section-kicker">
          <History size={15} aria-hidden="true" />
          Log pengukuran
        </span>
        <h2 id="history-heading">Riwayat pengukuran</h2>
        <span className="section-meta">{history.length} sampel</span>
      </div>

      <div className="table-wrap">
        <table className="history-table">
          <caption className="sr-only">Riwayat pengukuran sensor terbaru</caption>
          <thead>
            <tr>
              <th scope="col">Waktu</th>
              <th scope="col">Node</th>
              <th scope="col">Cahaya (lx)</th>
              <th scope="col">Suhu baterai (°C)</th>
              <th scope="col">Panel surya (°C)</th>
              <th scope="col">Tegangan baterai (V)</th>
              <th scope="col">Tegangan panel (V)</th>
            </tr>
          </thead>
          <tbody>
            {rows.map((row, index) => (
              <tr key={`${row.time}-${row.id}-${index}`}>
                <td>{new Date(row.time).toLocaleTimeString('id-ID')}</td>
                <td className="mono">{row.id}</td>
                <td>{formatRowValue(row.lux, 1)}</td>
                <td>{formatRowValue(row.temp, 1)}</td>
                <td>{formatRowValue(row.panel, 1)}</td>
                <td>{formatRowValue(row.battery, 2)}</td>
                <td>{formatRowValue(row.panelVoltage, 2)}</td>
              </tr>
            ))}
          </tbody>
        </table>
        {rows.length === 0 ? (
          <div className="empty-state">
            <span className="empty-orbit" aria-hidden="true" />
            <strong>Belum ada sampel</strong>
            <span>Data akan muncul setelah pesan MQTT atau log serial gateway diterima.</span>
          </div>
        ) : null}
      </div>
    </section>
  );
}
