import { Link2, Radio } from 'lucide-react';
import type { FormEvent } from 'react';
import type { ConnectionStatus } from '../hooks/useMqtt';
import { buildTopicPreview, mqttProviderPreset, type MqttProviderPresetId } from '../lib/validation';
import { StatusMessage } from './ui';

export function BrokerConnection({
  broker,
  prefix,
  username,
  password,
  credentialsNotice,
  status,
  onBrokerChange,
  onUsernameChange,
  onPresetChange,
  onPasswordChange,
  onPrefixChange,
  onConnect,
  onSave,
}: {
  broker: string;
  prefix: string;
  username: string;
  password: string;
  credentialsNotice: string;
  status: ConnectionStatus;
  onBrokerChange: (value: string) => void;
  onPresetChange: (preset: MqttProviderPresetId) => void;
  onUsernameChange: (value: string) => void;
  onPasswordChange: (value: string) => void;
  onPrefixChange: (value: string) => void;
  onConnect: () => void;
  onSave: () => void;
}) {
  function handleSubmit(event: FormEvent) {
    event.preventDefault();
    onConnect();
  }

  const selectedPreset = (['emqx', 'mosquitto', 'hivemq'] as const).find(
    (id) => mqttProviderPreset(id).url === broker,
  ) ?? 'custom';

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

      <label className="field broker-preset-field">
        <span>Template broker</span>
        <select
          value={selectedPreset}
          onChange={(event) => {
            if (event.target.value !== 'custom') onPresetChange(event.target.value as MqttProviderPresetId);
          }}
        >
          <option value="custom">Custom (URL di bawah)</option>
          <option value="emqx">EMQX public</option>
          <option value="mosquitto">Mosquitto test</option>
          <option value="hivemq">HiveMQ public</option>
        </select>
      </label>

      <form className="broker-form" onSubmit={handleSubmit}>
        <label className="field broker-url-field">
          <span>URL broker WebSocket</span>
          <input
            type="url"
            value={broker}
            onChange={(event) => onBrokerChange(event.target.value)}
            placeholder="wss://broker.emqx.io:8084/mqtt"
            autoComplete="url"
            required
          />
        </label>
        <label className="field">
          <span>Username (opsional)</span>
          <input
            type="text"
            value={username}
            onChange={(event) => onUsernameChange(event.target.value)}
            autoComplete="username"
          />
        </label>
        <label className="field">
          <span>Password (opsional)</span>
          <input
            type="password"
            value={password}
            onChange={(event) => onPasswordChange(event.target.value)}
            autoComplete="new-password"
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
      {credentialsNotice ? <p className="muted-copy small" role="status">{credentialsNotice}</p> : null}
      <p className="muted-copy small">
        Topik data: <code>{buildTopicPreview(prefix)}</code>. URL WebSocket dan prefix disimpan lokal di
        browser ini dan dipakai untuk menyambung ulang otomatis. Username/password hanya dipakai saat menyambungkan dan tidak disimpan; masukkan lagi bila kredensial dibutuhkan setelah koneksi ulang. Web dan gateway harus memakai broker serta prefix yang sama; broker publik dapat tidak tersedia atau diblokir jaringan.
      </p>
    </section>
  );
}
