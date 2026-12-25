import { lazy, Suspense, useCallback, useEffect, useState } from 'react';
import {
  Cable,
  History,
  LayoutDashboard,
  Moon,
  Network,
  SlidersHorizontal,
  Sun,
  SunMedium,
} from 'lucide-react';
import { BrokerConnection } from './components/BrokerConnection';
import { DataFlow } from './components/DataFlow';
const DeviceTools = lazy(() => import('./components/DeviceTools').then((module) => ({ default: module.DeviceTools })));
import { HistoryTable } from './components/HistoryTable';
import { Metrics } from './components/Metrics';
import { NetworkMap } from './components/NetworkMap';
import { NodeList } from './components/NodeList';
import { StatusPill } from './components/ui';
import { useMqtt } from './hooks/useMqtt';
import { useTelemetry } from './hooks/useTelemetry';
import { formatClock } from './lib/format';
import { loadPreferences, preferredTheme, savePreferences, saveTheme, type ThemeName } from './lib/preferences';
import { parseGatewayLine, parseMqttMessage } from './lib/telemetry';
import { cleanTopicPrefix, mqttProviderPreset, type MqttProviderPresetId } from './lib/validation';

export default function App() {
  const [initialPrefs] = useState(() => loadPreferences());
  const [theme, setTheme] = useState<ThemeName>(() => initialPrefs.theme ?? preferredTheme());
  const [broker, setBroker] = useState(initialPrefs.prefs.broker);
  const [brokerUsername, setBrokerUsername] = useState('');
  const [brokerPassword, setBrokerPassword] = useState('');
  const [brokerCredentialsNotice, setBrokerCredentialsNotice] = useState('');
  const [prefix, setPrefix] = useState(initialPrefs.prefs.prefix);
  const [mobilePane, setMobilePane] = useState<'dashboard' | 'controls'>('dashboard');

  const { data, sim, simTick, ingestReading, markSimEvent } = useTelemetry();

  const handleMqttMessage = useCallback(
    (topic: string, payload: string) => {
      const parsed = parseMqttMessage(topic, payload);
      if (!parsed) return;
      ingestReading(parsed.sourceId, parsed.transmitterId, parsed.data, parsed.fields);
      markSimEvent('dashboard');
    },
    [ingestReading, markSimEvent],
  );

  const mqtt = useMqtt(handleMqttMessage);

  const handleSerialLine = useCallback(
    (line: string) => {
      const trimmed = line.trim();
      const gateway = parseGatewayLine(trimmed);
      if (gateway) {
        ingestReading(gateway.sourceId, gateway.transmitterId, gateway.data, gateway.fields);
        markSimEvent('received');
        markSimEvent('dashboard');
        return;
      }
      if (/^\[gateway\] window open/.test(trimmed)) markSimEvent('window-open');
      else if (/^\[gateway\] window close/.test(trimmed)) markSimEvent('window-close');
      else if (/^\[gateway\] published topic=/.test(trimmed)) markSimEvent('published');
    },
    [ingestReading, markSimEvent],
  );

  useEffect(() => {
    document.documentElement.dataset.theme = theme;
    const themeColor = theme === 'dark' ? '#071411' : '#f4f7f1';
    const meta = document.querySelector('meta[name="theme-color"]');
    if (meta) meta.setAttribute('content', themeColor);
  }, [theme]);

  useEffect(() => {
    mqtt.connect(initialPrefs.prefs.broker, initialPrefs.prefs.prefix);
    // Connect once on startup using the saved settings or the safe public demo defaults.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  const toggleTheme = () => {
    const next: ThemeName = theme === 'dark' ? 'light' : 'dark';
    setTheme(next);
    saveTheme(next);
  };

  const connectBroker = () => {
    const hasCredentials = Boolean(brokerUsername || brokerPassword);
    const connected = mqtt.connect(broker, prefix, brokerUsername, brokerPassword);
    if (connected && hasCredentials) {
      setBrokerCredentialsNotice('Kredensial dipakai untuk koneksi ini saja dan tidak disimpan. Masukkan lagi bila menyambungkan ulang.');
      setBrokerUsername('');
      setBrokerPassword('');
    }
  };

  const chooseBrokerPreset = (presetId: MqttProviderPresetId) => {
    const preset = mqttProviderPreset(presetId);
    setBroker(preset.url);
    setBrokerCredentialsNotice('');
  };

  const saveBroker = () => {
    const nextPrefix = cleanTopicPrefix(prefix);
    setPrefix(nextPrefix);
    savePreferences({ broker: broker.trim(), prefix: nextPrefix });
    mqtt.subscribePrefix(nextPrefix);
  };

  const updateGatewayTopic = (nextPrefix: string) => {
    setPrefix(nextPrefix);
    savePreferences({ broker: broker.trim(), prefix: cleanTopicPrefix(nextPrefix) });
    mqtt.subscribePrefix(nextPrefix);
  };

  const nodeCount = Object.keys(data.nodes).length;
  const lastUpdate = data.latest.time
    ? `Data terakhir · ${formatClock(data.latest.time)}`
    : 'Menunggu data pertama';

  return (
    <>
      <a className="skip-link" href="#main">
        Lewati ke konten utama
      </a>

      <div className="ambient" aria-hidden="true">
        <span className="ambient-orb ambient-orb-solar" />
        <span className="ambient-orb ambient-orb-teal" />
      </div>

      <header className="site-header">
        <div className="container header-inner">
          <a className="brand" href="#ringkasan" aria-label="Solar Node Monitor, ke ringkasan">
            <span className="brand-mark">
              <SunMedium size={22} aria-hidden="true" />
            </span>
            <span className="brand-copy">
              <strong>Solar Node Monitor</strong>
              <small>BH1750 · NTC baterai &amp; panel · ESP-NOW</small>
            </span>
          </a>

          <nav className="site-nav" aria-label="Navigasi utama">
            <a href="#ringkasan" onClick={() => setMobilePane('dashboard')}>
              <LayoutDashboard size={15} aria-hidden="true" />
              Ringkasan
            </a>
            <a href="#jaringan" onClick={() => setMobilePane('dashboard')}>
              <Network size={15} aria-hidden="true" />
              Jaringan
            </a>
            <a href="#riwayat" onClick={() => setMobilePane('dashboard')}>
              <History size={15} aria-hidden="true" />
              Riwayat
            </a>
            <a href="#kontrol" onClick={() => setMobilePane('controls')}>
              <SlidersHorizontal size={15} aria-hidden="true" />
              Kontrol
            </a>
          </nav>

          <div className="header-actions">
            <StatusPill
              connected={mqtt.status.ok}
              label={mqtt.status.ok ? 'Broker terhubung' : 'Belum terhubung'}
            />
            <button
              className="icon-button"
              type="button"
              onClick={toggleTheme}
              aria-label={theme === 'dark' ? 'Ganti ke tema terang' : 'Ganti ke tema gelap'}
              title={theme === 'dark' ? 'Tema terang' : 'Tema gelap'}
            >
              {theme === 'dark' ? <Sun size={18} aria-hidden="true" /> : <Moon size={18} aria-hidden="true" />}
            </button>
          </div>
        </div>
      </header>

      <main id="main" className="container page">
        <nav className="mobile-panes" aria-label="Tampilan aplikasi">
          <button
            type="button"
            className={mobilePane === 'dashboard' ? 'is-active' : ''}
            aria-pressed={mobilePane === 'dashboard'}
            onClick={() => setMobilePane('dashboard')}
          >
            <LayoutDashboard size={16} aria-hidden="true" />
            Dasbor
          </button>
          <button
            type="button"
            className={mobilePane === 'controls' ? 'is-active' : ''}
            aria-pressed={mobilePane === 'controls'}
            onClick={() => setMobilePane('controls')}
          >
            <SlidersHorizontal size={16} aria-hidden="true" />
            Serial &amp; kontrol
          </button>
        </nav>
        <div className="workspace">
          <section
            className={`dashboard-pane ${mobilePane === 'controls' ? 'is-mobile-hidden' : ''}`}
            aria-label="Dasbor sensor"
          >
        <section className="hero" id="ringkasan" aria-labelledby="hero-heading">
          <div className="hero-copy">
            <p className="eyebrow">UNESA · Smart &amp; Sustainability Campus</p>
            <h1 id="hero-heading">
              Data sensor,
              <span> satu tempat.</span>
            </h1>
            <p className="hero-description">
              Dashboard demonstrasi data BH1750 serta dua NTC untuk suhu baterai dan panel surya yang
              dikirim lewat ESP-NOW ke gateway MQTT.
            </p>
            <div className="hero-meta">
              <span className="last-update">{lastUpdate}</span>
              <span className="hero-route">
                <Cable size={14} aria-hidden="true" />
                ESP-NOW → gateway → MQTT
              </span>
            </div>
          </div>

          <aside className="hero-instrument" aria-label="Ringkasan jaringan aktif">
            <div className="instrument-sun" aria-hidden="true">
              <span className="instrument-ring ring-one" />
              <span className="instrument-ring ring-two" />
              <span className="instrument-core">
                <SunMedium size={34} />
              </span>
            </div>
            <dl className="instrument-stats">
              <div>
                <dt>Node aktif</dt>
                <dd>{nodeCount}</dd>
              </div>
              <div>
                <dt>Sampel</dt>
                <dd>{data.history.length}</dd>
              </div>
              <div>
                <dt>Gateway</dt>
                <dd>{mqtt.status.ok ? 'Live' : 'Siaga'}</dd>
              </div>
            </dl>
          </aside>
        </section>

        <div className="top-grid">
          <BrokerConnection
            broker={broker}
            username={brokerUsername}
            password={brokerPassword}
            prefix={prefix}
            status={mqtt.status}
            onBrokerChange={setBroker}
            onPresetChange={chooseBrokerPreset}
            onUsernameChange={(value) => { setBrokerUsername(value); setBrokerCredentialsNotice(''); }}
            onPasswordChange={(value) => { setBrokerPassword(value); setBrokerCredentialsNotice(''); }}
            credentialsNotice={brokerCredentialsNotice}
            onPrefixChange={setPrefix}
            onConnect={connectBroker}
            onSave={saveBroker}
          />
          <Metrics latest={data.latest} history={data.history} />
        </div>

        <div className="live-grid" id="jaringan">
          <NetworkMap rssi={data.rssi} relays={data.relays} />
          <NodeList nodes={data.nodes} />
        </div>

        <div className="history-section" id="riwayat">
          <HistoryTable history={data.history} />
        </div>

        <DataFlow sim={sim} tick={simTick} />

          </section>
          <aside
            id="kontrol"
            className={`control-section ${mobilePane === 'dashboard' ? 'is-mobile-hidden' : ''}`}
            aria-label="Serial dan konfigurasi perangkat"
          >
          <div className="control-intro">
            <p className="eyebrow">Perangkat &amp; jaringan</p>
            <h2>Kontrol lapangan</h2>
            <p>
              Serial monitor, perangkat mesh, Wi-Fi gateway, dan konfigurasi broker dikirim langsung melalui
              USB. Tidak ada kredensial yang disimpan di browser.
            </p>
          </div>
          <Suspense fallback={<p className="panel muted-copy" role="status">Memuat kontrol perangkat…</p>}>
            <DeviceTools
              onLine={handleSerialLine}
              onTopicChange={updateGatewayTopic}
              theme={theme}
            />
          </Suspense>
          </aside>
        </div>
      </main>

      <footer className="site-footer">
        <div className="container footer-inner">
          <span>Demo edukatif · Prototipe magang sensor cahaya bertenaga surya</span>
          <span>{mqtt.status.message}</span>
        </div>
      </footer>
    </>
  );
}
