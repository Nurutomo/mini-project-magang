import { Link2, Radio } from 'lucide-react';
import type { FormEvent } from 'react';
import type { ConnectionStatus } from '../hooks/useMqtt';
import { buildTopicPreview } from '../lib/validation';
import { StatusMessage } from './ui';

export function BrokerConnection({
  broker,
  prefix,
  status,
  onBrokerChange,
  onPrefixChange,
  onConnect,
  onSave,
}: {
  broker: string;
  prefix: string;
  status: ConnectionStatus;
  onBrokerChange: (value: string) => void;
  onPrefixChange: (value: string) => void;
  onConnect: () => void;
  onSave: () => void;
}) {
  function handleSubmit(event: FormEvent) {
    event.preventDefault();
    onConnect();
  }

  return (
    <section className="panel broker-panel" aria-labelledby="broker-heading">
      <div className="section-head">
        <span className="section-kicker">
          <Link2 size={15} aria-hidden="true" />
          MQTT over WebSocket
        </span>
        <h2 id="broker-heading">Koneksi broker</h2>
        <span className="section-meta">TLS direkomendasikan</span>
      </div>

      <form className="broker-form" onSubmit={handleSubmit}>
        <label className="field broker-url-field">
          <span>URL broker WebSocket</span>
          <input
            type="url"
            value={broker}
            onChange={(event) => onBrokerChange(event.target.value)}
            placeholder="wss://broker.example:8081"
            autoComplete="url"
            required
          />
        </label>
        <button className="button button-primary" type="submit">
          <Radio size={16} aria-hidden="true" />
          Hubungkan
        </button>
      </form>

      <div className="broker-prefix-row">
        <label className="field">
          <span>Prefix topik MQTT</span>
          <input
            type="text"
            value={prefix}
            onChange={(event) => onPrefixChange(event.target.value)}
            autoComplete="off"
            spellCheck={false}
          />
        </label>
        <button className="button" type="button" onClick={onSave}>
          Simpan lokal
        </button>
      </div>

      <StatusMessage error={!status.ok && /gagal|tidak valid|offline/i.test(status.message)}>
        {status.message}
      </StatusMessage>
      <p className="muted-copy small">
        Topik data: <code>{buildTopicPreview(prefix)}</code>. URL WebSocket dan prefix disimpan lokal di
        browser ini dan dipakai untuk menyambung ulang otomatis. Web dan gateway harus memakai broker serta prefix yang sama; broker publik dapat tidak tersedia atau diblokir jaringan.
      </p>
    </section>
  );
}
