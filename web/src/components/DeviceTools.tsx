import { useCallback, useEffect, useRef, useState, type FormEvent } from 'react';
import { FitAddon } from '@xterm/addon-fit';
import { Terminal } from '@xterm/xterm';
import type { ESPLoader as ESPLoaderType, Transport as TransportType } from 'esptool-js';
import { Button, Field, StatusMessage } from './ui';
import {
  cleanTopicPrefix,
  mqttGatewayCommands,
  validateActiveWindow,
  validateMeshSettings,
  validateMqttGateway,
  validateWifiCredentials,
  wifiCommand,
  type MqttGatewaySettings,
} from '../lib/validation';
import {
  firmwareChipFamily,
  firmwareChipMatches,
  firmwareTargetForSelection,
  meshStatusForLine,
  parseFirmwareManifest,
  parseMeshConfig,
  parseWifiScanLine,
  resolveFirmwarePartUrl,
  validFlashBaud,
  wifiNetworkLabel,
  wifiScanAuth,
} from '../device/protocol';
import { SerialSession, errorText, type SerialState } from '../device/serialSession';
import '../device/DeviceTools.css';
import '@xterm/xterm/css/xterm.css';

export interface DeviceToolsProps {
  onLine: (line: string) => void;
  onTopicChange: (prefix: string) => void;
  theme: 'light' | 'dark';
}

type Status = { message: string; error: boolean };
type AuthMode = 'psk' | 'enterprise';
type TransportMode = 'tcp' | 'websocket';
type TlsMode = 'on' | 'off';
type ScanNetwork = NonNullable<ReturnType<typeof parseWifiScanLine>>;
type BoardFamily = 'ESP32' | 'ESP32-C3';
type FirmwareRole = 'gateway' | 'sensor-relay';

const CLEAR_WIFI_MESSAGE = 'Hapus profil Wi-Fi tersimpan di NVS gateway? Perangkat akan kehilangan kredensial Wi-Fi aktif.';
const CLEAR_MQTT_MESSAGE = 'Reset broker MQTT tersimpan ke default wss://broker.emqx.io:8084/mqtt? Gateway perlu reboot.';

export function DeviceTools({ onLine, onTopicChange, theme }: DeviceToolsProps) {
  const [baudRate, setBaudRate] = useState('115200');
  const [flashRole, setFlashRole] = useState<FirmwareRole>('gateway');
  const [detectedChip, setDetectedChip] = useState<string | null>(null);
  const [flashEraseAll, setFlashEraseAll] = useState(false);
  const [flashBaud, setFlashBaud] = useState('921600');
  const [flashStatus, setFlashStatus] = useState<Status>({
    message: 'Gunakan Chrome/Edge desktop melalui HTTPS. Pilih port di Serial monitor, lalu upload memakai port yang sama.',
    error: false,
  });
  const [flashProgress, setFlashProgress] = useState(0);
  const [flashing, setFlashing] = useState(false);
  const [eraseConfirmed, setEraseConfirmed] = useState(false);
  const terminalHost = useRef<HTMLDivElement>(null);
  const terminalRef = useRef<Terminal | null>(null);
  const terminalFitRef = useRef<FitAddon | null>(null);
  const serialRef = useRef<SerialSession | null>(null);
  const onLineRef = useRef(onLine);
  const baudRef = useRef(baudRate);
  const wifiScanningRef = useRef(false);
  const wifiScanCountRef = useRef(0);
  const [serialState, setSerialState] = useState<SerialState>({ connected: false, keepAlive: false, paused: false });
  const [serialStatus, setSerialStatus] = useState<Status>({
    message: 'Pilih port satu kali; setelah itu halaman memeriksa USB dan menyambung ulang otomatis.',
    error: false,
  });
  const [serialCommand, setSerialCommand] = useState('');

  const [meshChannel, setMeshChannel] = useState('1');
  const [meshSensorMs, setMeshSensorMs] = useState('300000');
  const [meshBeaconMs, setMeshBeaconMs] = useState('1000');
  const [meshWindowMs, setMeshWindowMs] = useState('3000');
  const [meshStatus, setMeshStatus] = useState<Status>({ message: 'Gateway akan mengatur beacon dan node mengadopsi konfigurasi yang diterima.', error: false });
  const meshAwaiting = useRef(false);
  const meshTimer = useRef<ReturnType<typeof setTimeout> | null>(null);

  const [wifiAuth, setWifiAuth] = useState<AuthMode>('psk');
  const [wifiSsid, setWifiSsid] = useState('');
  const [wifiUsername, setWifiUsername] = useState('');
  const [wifiIdentity, setWifiIdentity] = useState('');
  const [wifiPassword, setWifiPassword] = useState('');
  const [wifiStatus, setWifiStatus] = useState<Status>({ message: 'Koneksi ke gateway memakai serial USB. Hasil pindai tampil di daftar ini.', error: false });
  const [wifiScanning, setWifiScanning] = useState(false);
  const [wifiNetworks, setWifiNetworks] = useState<ScanNetwork[]>([]);
  const [wifiSelection, setWifiSelection] = useState('');

  const [mqttHost, setMqttHost] = useState('broker.emqx.io');
  const [mqttTransport, setMqttTransport] = useState<TransportMode>('websocket');
  const [mqttPort, setMqttPort] = useState('8084');
  const [mqttPath, setMqttPath] = useState('/mqtt');
  const [mqttTls, setMqttTls] = useState<TlsMode>('on');
  const [mqttUsername, setMqttUsername] = useState('');
  const [mqttPassword, setMqttPassword] = useState('');
  const [mqttPrefix, setMqttPrefix] = useState('unesa/ussc/sensor');
  const [mqttStatus, setMqttStatus] = useState<Status>({ message: 'Hubungkan serial gateway terlebih dahulu. Password tidak disimpan di browser.', error: false });

  const chipFamily: BoardFamily | null = detectedChip ? firmwareChipFamily(detectedChip) : null;
  const connected = serialState.connected;

  const reportLine = useCallback((rawLine: string) => {
    onLineRef.current(rawLine);
    if (meshAwaiting.current) {
      const config = parseMeshConfig(rawLine.trim());
      if (config) {
        setMeshChannel(config.channel);
        setMeshSensorMs(config.sensorMs);
        setMeshBeaconMs(config.beaconMs);
        setMeshWindowMs(config.windowMs);
        meshAwaiting.current = false;
        if (meshTimer.current) clearTimeout(meshTimer.current);
        meshTimer.current = null;
        setMeshStatus({ message: 'Konfigurasi mesh dibaca dari gateway.', error: false });
      } else {
        const result = meshStatusForLine(rawLine.trim());
        if (result) {
          meshAwaiting.current = false;
          if (meshTimer.current) clearTimeout(meshTimer.current);
          meshTimer.current = null;
          setMeshStatus({ message: result.text, error: result.error });
        }
      }
    }

    if (rawLine.includes('WIFI_SCAN_BEGIN')) {
      wifiScanningRef.current = true;
      wifiScanCountRef.current = 0;
      setWifiScanning(true);
      setWifiNetworks([]);
      setWifiSelection('');
      setWifiStatus({ message: 'Memindai jaringan 2,4 GHz…', error: false });
      return;
    }
    if (wifiScanningRef.current) {
      const network = parseWifiScanLine(rawLine);
      if (network) {
        ++wifiScanCountRef.current;
        setWifiNetworks((current) => [...current, network]);
      }
      if (rawLine.startsWith('[wifi] scan failed')) {
        setWifiStatus({ message: rawLine.trim(), error: true });
      }
      if (rawLine.includes('WIFI_SCAN_DONE')) {
        wifiScanningRef.current = false;
        setWifiScanning(false);
        const count = wifiScanCountRef.current;
        setWifiStatus((current) => current.error ? current : {
          message: count ? `Pemindaian selesai: ${count} jaringan ditemukan. Pilih jaringan untuk mengisi SSID.` : 'Tidak ada jaringan ditemukan.',
          error: false,
        });
      }
    }
  }, []);

  useEffect(() => {
    onLineRef.current = onLine;
  }, [onLine]);

  useEffect(() => {
    baudRef.current = baudRate;
  }, [baudRate]);

  useEffect(() => {
    const terminal = new Terminal({
      convertEol: true,
      cursorBlink: true,
      scrollback: 3000,
      screenReaderMode: true,
      theme: { background: '#101713', foreground: '#e8f1e9', cursor: '#c6ed78' },
    });
    const fit = new FitAddon();
    terminal.loadAddon(fit);
    if (terminalHost.current) {
      terminal.open(terminalHost.current);
      fit.fit();
    }
    const dataSubscription = terminal.onData((data) => {
      void serialRef.current?.writeRaw(data).catch((error: unknown) =>
        setSerialStatus({ message: `Serial write: ${errorText(error)}`, error: true }),
      );
    });
    terminalRef.current = terminal;
    terminalFitRef.current = fit;
    const resize = () => fit.fit();
    window.addEventListener('resize', resize);
    return () => {
      dataSubscription.dispose();
      window.removeEventListener('resize', resize);
      terminal.dispose();
      terminalRef.current = null;
      terminalFitRef.current = null;
    };
  }, []);

  useEffect(() => {
    if (terminalRef.current) {
      terminalRef.current.options.theme = {
        background: '#101713',
        foreground: '#e8f1e9',
        cursor: '#c6ed78',
      };
    }
  }, [theme]);

  useEffect(() => {
    const session = new SerialSession(
      {
        onLine: reportLine,
        onData: (text) => terminalRef.current?.write(text),
        onStatus: (message, error = false) => setSerialStatus({ message, error }),
        onStateChange: setSerialState,
      },
      () => Number(baudRef.current) || 115200,
    );
    serialRef.current = session;
    if (!session.supported()) {
      setSerialStatus({
        message: 'Web Serial tidak didukung di browser ini. Gunakan Chrome/Edge desktop melalui HTTPS.',
        error: true,
      });
    } else {
      void session.autoConnect();
    }
    return () => {
      session.dispose();
      if (serialRef.current === session) serialRef.current = null;
    };
  }, [reportLine]);

  useEffect(() => () => {
    if (meshTimer.current) clearTimeout(meshTimer.current);
  }, []);

  const setFlashMessage = (message: string, error = false) => setFlashStatus({ message, error });

  const sendCommands = useCallback(async (
    commands: string[],
    success: string,
    setStatus: (status: Status) => void,
  ): Promise<boolean> => {
    const session = serialRef.current;
    if (!session?.isConnected()) {
      setStatus({ message: 'Sambungkan serial gateway terlebih dahulu.', error: true });
      return false;
    }
    try {
      await session.send(commands);
      setStatus({ message: success, error: false });
      return true;
    } catch (error) {
      setStatus({ message: `Gagal mengirim: ${errorText(error)}`, error: true });
      return false;
    }
  }, []);

  const requestMeshResponse = () => {
    meshAwaiting.current = true;
    if (meshTimer.current) clearTimeout(meshTimer.current);
    meshTimer.current = setTimeout(() => {
      meshAwaiting.current = false;
      meshTimer.current = null;
      setMeshStatus({ message: 'Tidak ada respons mesh gateway. Pastikan koneksi serial dan firmware gateway aktif.', error: true });
    }, 4000);
  };

  const showMesh = async () => {
    if (await sendCommands(['mesh show'], 'Permintaan konfigurasi dikirim.', setMeshStatus)) requestMeshResponse();
  };

  const saveMesh = async () => {
    const values = { channel: Number(meshChannel), sensorMs: Number(meshSensorMs), beaconMs: Number(meshBeaconMs) };
    const validation = validateMeshSettings(values);
    if (!validation.ok) {
      setMeshStatus({ message: validation.message, error: true });
      return;
    }
    if (await sendCommands(
      [`mesh set ${values.channel} ${values.sensorMs} ${values.beaconMs}`],
      'Menunggu konfirmasi gateway…',
      setMeshStatus,
    )) requestMeshResponse();
  };

  const saveMeshWindow = async () => {
    const value = Number(meshWindowMs);
    const validation = validateActiveWindow(value);
    if (!validation.ok) {
      setMeshStatus({ message: validation.message, error: true });
      return;
    }
    if (await sendCommands([`mesh window ${value}`], 'Memperbarui active window…', setMeshStatus)) requestMeshResponse();
  };

  const scanWifi = async () => {
    wifiScanningRef.current = false;
    wifiScanCountRef.current = 0;
    setWifiNetworks([]);
    setWifiSelection('');
    setWifiScanning(false);
    if (await sendCommands(['wifi scan'], 'Pemindaian dikirim ke gateway; menunggu hasil…', setWifiStatus)) {
      setWifiStatus({ message: 'Pemindaian dikirim ke gateway; menunggu daftar jaringan…', error: false });
    }
  };

  const saveWifi = async () => {
    const credentials = {
      auth: wifiAuth,
      ssid: wifiSsid,
      password: wifiPassword,
      username: wifiUsername,
      identity: wifiIdentity,
    };
    const validation = validateWifiCredentials(credentials);
    if (!validation.ok) {
      setWifiStatus({ message: validation.message, error: true });
      return;
    }
    if (await sendCommands(
      [wifiCommand(credentials), 'wifi save'],
      'Profil disimpan di gateway. Klik “Sambungkan” untuk menerapkan. Password tidak disimpan di halaman.',
      setWifiStatus,
    )) setWifiPassword('');
  };

  const saveMqtt = async () => {
    const settings: MqttGatewaySettings = {
      host: mqttHost,
      port: mqttPort,
      transport: mqttTransport,
      wsPath: mqttPath,
      wsTls: mqttTls,
      username: mqttUsername,
      password: mqttPassword,
      topicPrefix: mqttPrefix,
    };
    const validation = validateMqttGateway(settings);
    if (!validation.ok) {
      setMqttStatus({ message: validation.message, error: true });
      return;
    }
    const prefix = cleanTopicPrefix(mqttPrefix);
    const sent = await sendCommands(
      mqttGatewayCommands(settings),
      'Broker, transport, prefix topik, dan kredensial (jika diisi) disimpan di NVS gateway. Password tidak disimpan di browser.',
      setMqttStatus,
    );
    if (sent) {
      setMqttPassword('');
      setMqttPrefix(prefix);
      onTopicChange(prefix);
    }
  };

  const flashFirmware = async () => {
    if (flashing) return;
    if (!serialRef.current?.isConnected()) {
      setFlashMessage('Sambungkan serial dan pilih port terlebih dahulu.', true);
      return;
    }
    if (!validFlashBaud(Number(flashBaud))) {
      setFlashMessage('Kecepatan upload tidak valid.', true);
      return;
    }
    if (!flashRole) {
      setFlashMessage('Pilih peran firmware terlebih dahulu.', true);
      return;
    }
    if (!eraseConfirmed) {
      setFlashMessage('Centang konfirmasi sebelum upload.', true);
      return;
    }
    setFlashing(true);
    setFlashProgress(0);
    let lastProgress = 0;
    let port: SerialPort | null = null;
    let transport: TransportType | null = null;
    try {
      setFlashMessage('Menyiapkan port serial yang sama…');
      port = await serialRef.current.pauseForFlash();
      const baud = Number(flashBaud);
      const { ESPLoader, Transport } = await import('esptool-js');
      transport = new Transport(port);
      setFlashMessage(`Menghubungkan pada ${baud} baud…`);
      const loader: ESPLoaderType = new ESPLoader({
        transport,
        baudrate: baud,
        romBaudrate: 115200,
        terminal: {
          clean: () => {},
          write: (text: string) => setFlashMessage(text),
          writeLine: (text: string) => setFlashMessage(text),
        },
      });
      const detected = await loader.main();
      const detectedName = loader.chip.CHIP_NAME;
      setDetectedChip(detectedName);
      const detectedFamily = firmwareChipFamily(detectedName);
      const selectedTarget = firmwareTargetForSelection(flashRole, detectedFamily);
      if (!selectedTarget) {
        throw new Error(`Board ${detectedName} belum didukung oleh firmware ini.`);
      }
      setDetectedChip(detectedName);
      setFlashMessage(`Board terdeteksi: ${selectedTarget.label}. Menyiapkan firmware…`);
      if (!firmwareChipMatches(detectedName, selectedTarget.chipFamily)) {
        throw new Error(`Board terdeteksi sebagai ${loader.chip.CHIP_NAME}; firmware ini untuk ${selectedTarget.chipFamily}. Tidak ada flash yang ditulis.`);
      }
      const base = new URL(`firmware/${selectedTarget.id}/`, window.location.href);
      const manifestResponse = await fetch(new URL('manifest.json', base));
      if (!manifestResponse.ok) throw new Error(`Manifest tidak ditemukan (${manifestResponse.status})`);
      const manifestResult = parseFirmwareManifest(await manifestResponse.json(), selectedTarget);
      if (!manifestResult.ok) throw new Error(manifestResult.message);
      const files: { address: number; data: Uint8Array }[] = [];
      for (const part of manifestResult.parts) {
        const url = resolveFirmwarePartUrl(base, part.path, window.location.origin);
        if (!url) throw new Error('Path firmware berada di luar origin halaman.');
        setFlashMessage(`Unduh ${part.path}…`);
        const response = await fetch(url);
        if (!response.ok) throw new Error(`Unduhan gagal (${response.status}): ${part.path}`);
        files.push({ address: part.offset, data: new Uint8Array(await response.arrayBuffer()) });
      }
      if (flashEraseAll) {
        setFlashMessage('Menghapus seluruh flash termasuk NVS…');
        await loader.eraseFlash();
      }
      setFlashMessage(`${detected} cocok; ${flashEraseAll ? 'NVS juga akan dihapus' : 'NVS akan dipertahankan'}; mulai flashing…`);
      await loader.writeFlash({
        fileArray: files,
        flashSize: 'keep',
        flashMode: 'keep',
        flashFreq: 'keep',
        eraseAll: false,
        compress: true,
        reportProgress: (_index, written, total) => {
          const next = total ? Math.min(100, Math.round((written / total) * 100)) : 0;
          if (next !== lastProgress) {
            lastProgress = next;
            setFlashProgress(next);
          }
        },
      });
      await loader.after();
      setFlashProgress(100);
      setFlashMessage('Flash selesai. Board akan restart dengan firmware baru.');
    } catch (error) {
      setFlashMessage(`Gagal: ${errorText(error)}`, true);
    } finally {
      if (transport) {
        try {
          await transport.disconnect();
        } catch {
          // The board may already have rebooted or disconnected.
        }
      }
      if (port && serialRef.current) await serialRef.current.resumeAfterFlash(port);
      setEraseConfirmed(false);
      setFlashing(false);
    }
  };

  const sendTerminalCommand = async (event: FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    const command = serialCommand;
    if (!command.trim()) return;
    try {
      await serialRef.current?.send([command]);
      setSerialCommand('');
    } catch (error) {
      setSerialStatus({ message: `Gagal mengirim: ${errorText(error)}`, error: true });
    }
  };

  return (
    <section className="control-deck device-tools" aria-label="Kontrol perangkat dan jaringan">
      <details className="panel device-panel" open>
        <summary className="device-summary">Unggah firmware <span>USB serial · ESP32</span></summary>
        <p className="hint device-copy">Chip ESP32 akan dideteksi otomatis saat upload dimulai. Pilih peran perangkat saja; board harus disambungkan lewat serial lebih dahulu.</p>
        <div className="field-grid">
          <Field label="Peran perangkat">
            <select value={flashRole ?? ''} onChange={(event) => setFlashRole(event.target.value as FirmwareRole || null)}>
              <option value="">Pilih peran…</option>
              <option value="gateway">Gateway + OLED</option>
              <option value="sensor-relay">Sensor + relay</option>
            </select>
          </Field>
          <Field label="Board terdeteksi">
            <input readOnly value={detectedChip ?? 'Akan dideteksi dari USB saat mulai upload'} />
          </Field>
          <Field label="Kecepatan upload">
            <select value={flashBaud} onChange={(event) => setFlashBaud(event.target.value)}>
              {[115200, 230400, 460800, 921600].map((rate) => <option key={rate} value={rate}>{rate} baud{rate === 115200 ? ' · kompatibel' : rate === 921600 ? ' · cepat' : ''}</option>)}
            </select>
          </Field>
        </div>
        <p className="hint">Firmware target akan dipilih setelah deteksi chip ESP32; manifest: <code>{flashRole && chipFamily ? `firmware/${firmwareTargetForSelection(flashRole, chipFamily)?.id}/manifest.json` : 'menunggu board'}</code></p>
        <div className="device-progress" role="progressbar" aria-label="Kemajuan upload firmware" aria-valuemin={0} aria-valuemax={100} aria-valuenow={flashProgress}>
          <span style={{ width: `${flashProgress}%` }} />
        </div>
        <label className="device-confirm">
          <input type="checkbox" checked={flashEraseAll} disabled={flashing} onChange={(event) => { setFlashEraseAll(event.target.checked); setEraseConfirmed(false); }} />
          <span>Hapus seluruh flash termasuk NVS. Jika tidak dicentang, firmware diperbarui tanpa menghapus NVS (profil Wi-Fi, broker MQTT, dan mesh dipertahankan).</span>
        </label>
        <label className="device-confirm">
          <input type="checkbox" checked={eraseConfirmed} disabled={flashing} onChange={(event) => setEraseConfirmed(event.target.checked)} />
          <span>Saya memahami firmware akan ditulis ke perangkat{flashEraseAll ? ' dan seluruh konfigurasi NVS akan dihapus' : '; konfigurasi NVS yang ada dipertahankan'}.</span>
        </label>
        <div className="actions device-actions">
          <Button variant="primary" type="button" onClick={() => void flashFirmware()} disabled={flashing || !connected || !eraseConfirmed}>
            {flashing ? 'Mengunggah…' : flashEraseAll ? 'Upload dan hapus NVS' : 'Upload dan pertahankan NVS'}
          </Button>
        </div>
        <StatusMessage error={flashStatus.error}>{flashStatus.message}</StatusMessage>
      </details>

      <details className="panel device-panel" open onToggle={(event) => { if (event.currentTarget.open) requestAnimationFrame(() => terminalFitRef.current?.fit()); }}>
        <summary className="device-summary">Serial monitor <span>{connected ? 'Terhubung' : serialState.keepAlive ? 'Memeriksa USB…' : 'Terputus'}</span></summary>
        <div className="actions device-actions">
          <Button variant="primary" type="button" onClick={() => void serialRef.current?.connect()} disabled={connected || serialState.paused}>Sambungkan serial</Button>
          <Button type="button" onClick={() => void serialRef.current?.disconnect()} disabled={!serialState.keepAlive}>Putuskan</Button>
          <Button type="button" onClick={() => terminalRef.current?.clear()}>Bersihkan terminal</Button>
        </div>
        <div className="field-grid device-serial-options">
          <Field label="Baud rate serial">
            <select value={baudRate} onChange={(event) => setBaudRate(event.target.value)}>
              {[9600, 19200, 38400, 57600, 115200, 230400].map((rate) => <option key={rate} value={rate}>{rate} baud</option>)}
            </select>
          </Field>
        </div>
        <div ref={terminalHost} className="device-terminal" aria-label="Serial monitor terminal" />
        <form className="device-command actions" onSubmit={(event) => void sendTerminalCommand(event)}>
          <label className="sr-only" htmlFor="serial-command">Perintah serial</label>
          <input id="serial-command" value={serialCommand} maxLength={6000} autoComplete="off" placeholder="Kirim perintah, contoh: help" onChange={(event) => setSerialCommand(event.target.value)} />
          <Button type="submit" disabled={!connected || !serialCommand.trim()}>Kirim</Button>
        </form>
        <StatusMessage error={serialStatus.error}>{serialStatus.message}</StatusMessage>
      </details>

      <details className="panel device-panel">
        <summary className="device-summary">Mesh ESP-NOW <span>Konfigurasi gateway dan node</span></summary>
        <div className="field-grid">
          <Field label="Channel radio (1–13)"><input type="number" min="1" max="13" value={meshChannel} onChange={(event) => setMeshChannel(event.target.value)} /></Field>
          <Field label="Interval sensor (ms, 500–86400000)"><input type="number" min="500" max="86400000" value={meshSensorMs} onChange={(event) => setMeshSensorMs(event.target.value)} /></Field>
          <Field label="Interval beacon (ms, 100–30000)"><input type="number" min="100" max="30000" value={meshBeaconMs} onChange={(event) => setMeshBeaconMs(event.target.value)} /></Field>
          <Field label="Active window (ms, 200–86400000)"><input type="number" min="200" max="86400000" value={meshWindowMs} onChange={(event) => setMeshWindowMs(event.target.value)} /></Field>
        </div>
        <div className="actions device-actions">
          <Button type="button" onClick={() => void showMesh()} disabled={!connected}>Baca konfigurasi</Button>
          <Button variant="primary" type="button" onClick={() => void saveMesh()} disabled={!connected}>Simpan interval/channel</Button>
          <Button type="button" onClick={() => void saveMeshWindow()} disabled={!connected}>Simpan active window</Button>
        </div>
        <StatusMessage error={meshStatus.error}>{meshStatus.message}</StatusMessage>
      </details>

      <details className="panel device-panel">
        <summary className="device-summary">Pengaturan Wi-Fi gateway <span>serial USB · 2,4 GHz</span></summary>
        <p className="hint device-copy">Kredensial hanya dikirim ke gateway lewat USB. SSID, username, identity, dan password boleh berisi spasi; input tetap di-quote otomatis, password tidak disimpan di browser.</p>
        <div className="field-grid">
          <Field label="Jenis jaringan">
            <select value={wifiAuth} onChange={(event) => setWifiAuth(event.target.value as AuthMode)}>
              <option value="psk">Wi-Fi biasa (WPA2-PSK)</option>
              <option value="enterprise">Enterprise (PEAP/MSCHAPv2)</option>
            </select>
          </Field>
          <Field label="SSID"><input type="text" maxLength={32} autoComplete="off" value={wifiSsid} onChange={(event) => setWifiSsid(event.target.value)} placeholder="Nama jaringan Wi-Fi" /></Field>
          {wifiAuth === 'enterprise' ? <>
            <Field label="Username enterprise"><input type="text" maxLength={128} autoComplete="username" value={wifiUsername} onChange={(event) => setWifiUsername(event.target.value)} /></Field>
            <Field label="Identity (opsional)"><input type="text" maxLength={128} autoComplete="off" value={wifiIdentity} onChange={(event) => setWifiIdentity(event.target.value)} /></Field>
          </> : null}
          <Field label="Password"><input type="password" maxLength={128} autoComplete="new-password" value={wifiPassword} onChange={(event) => setWifiPassword(event.target.value)} /></Field>
        </div>
        <div className="actions device-actions">
          <Button type="button" onClick={() => void scanWifi()} disabled={!connected || wifiScanning}>Pindai jaringan</Button>
          <Button variant="primary" type="button" onClick={() => void saveWifi()} disabled={!connected}>Simpan di gateway</Button>
          <Button type="button" onClick={() => void sendCommands(['wifi apply'], 'Gateway sedang menghubungkan profil yang aktif.', setWifiStatus)} disabled={!connected}>Sambungkan</Button>
          <Button type="button" onClick={() => { if (window.confirm(CLEAR_WIFI_MESSAGE)) void sendCommands(['wifi clear'], 'Perintah hapus terkirim; reboot untuk memakai konfigurasi build.', setWifiStatus); }} disabled={!connected}>Hapus tersimpan</Button>
        </div>
        <Field label="Jaringan terdeteksi">
          <select
            value={wifiSelection}
            disabled={wifiScanning || wifiNetworks.length === 0}
            onChange={(event) => {
              const value = event.target.value;
              setWifiSelection(value);
              const network = value === '' ? null : wifiNetworks[Number(value)];
              if (!network) return;
              setWifiSsid(network.ssid);
              const auth = wifiScanAuth(network);
              if (auth) setWifiAuth(auth);
              setWifiStatus({ message: `${network.ssid || 'Jaringan tersembunyi'} dipilih (${network.auth || 'keamanan tidak diketahui'}). Masukkan kredensial, lalu simpan.`, error: false });
            }}
          >
            <option value="">{wifiScanning ? 'Memindai jaringan…' : wifiNetworks.length ? 'Pilih jaringan…' : 'Tekan “Pindai jaringan” untuk melihat jaringan'}</option>
            {wifiNetworks.map((network, index) => <option key={`${index}-${network.ssid}`} value={index}>{wifiNetworkLabel(network)}</option>)}
          </select>
        </Field>
        <StatusMessage error={wifiStatus.error}>{wifiStatus.message}</StatusMessage>
        <p className="hint">Nonaktifkan local echo bila tersedia; masukan sensitif mungkin tampak di terminal jika echo aktif.</p>
      </details>

      <details className="panel device-panel">
        <summary className="device-summary">Konfigurasi broker gateway <span>disimpan di NVS</span></summary>
        <div className="field-grid">
          <Field label="Host MQTT"><input type="text" maxLength={253} autoComplete="off" value={mqttHost} onChange={(event) => setMqttHost(event.target.value)} /></Field>
          <Field label="Transport">
            <select value={mqttTransport} onChange={(event) => {
              const next = event.target.value as TransportMode;
              setMqttTransport(next);
              setMqttPort(next === 'websocket' ? (mqttTls === 'on' ? '443' : '80') : '1883');
            }}>
              <option value="tcp">TCP (1883/8883)</option>
              <option value="websocket">WebSocket (ws/wss)</option>
            </select>
          </Field>
          <Field label="Port"><input type="number" min="1" max="65535" value={mqttPort} onChange={(event) => setMqttPort(event.target.value)} /></Field>
          {mqttTransport === 'websocket' ? <>
            <Field label="Path WebSocket"><input type="text" maxLength={128} autoComplete="off" value={mqttPath} onChange={(event) => setMqttPath(event.target.value)} /></Field>
            <Field label="TLS WebSocket">
              <select value={mqttTls} onChange={(event) => {
                const next = event.target.value as TlsMode;
                setMqttTls(next);
                setMqttPort(next === 'on' ? '443' : '80');
              }}>
                <option value="on">wss (TLS)</option>
                <option value="off">ws (tanpa TLS)</option>
              </select>
            </Field>
          </> : null}
          <Field label="Username (opsional)"><input type="text" autoComplete="off" value={mqttUsername} onChange={(event) => setMqttUsername(event.target.value)} /></Field>
          <Field label="Password (opsional)"><input type="password" autoComplete="new-password" value={mqttPassword} onChange={(event) => setMqttPassword(event.target.value)} /></Field>
          <Field label="Prefix topik MQTT gateway"><input type="text" maxLength={200} autoComplete="off" value={mqttPrefix} onChange={(event) => setMqttPrefix(event.target.value)} /></Field>
        </div>
        <div className="actions device-actions">
          <Button variant="primary" type="button" onClick={() => void saveMqtt()} disabled={!connected}>Simpan di gateway</Button>
          <Button type="button" onClick={() => { if (window.confirm(CLEAR_MQTT_MESSAGE)) void sendCommands(['mqtt clear'], 'Pengaturan broker tersimpan dihapus; reboot gateway untuk memuat default.', setMqttStatus); }} disabled={!connected}>Reset ke default</Button>
        </div>
        <StatusMessage error={mqttStatus.error}>{mqttStatus.message}</StatusMessage>
        <p className="hint">Broker publik tidak privat. TCP port 1883 tidak terenkripsi; WSS terenkripsi, tetapi sertifikat broker belum diverifikasi gateway.</p>
      </details>
    </section>
  );
}
