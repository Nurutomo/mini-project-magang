export type ValidationResult = { ok: true } | { ok: false; message: string };

export const DEFAULT_BROKER_URL = 'wss://test.mosquitto.org:8081';
export const DEFAULT_TOPIC_PREFIX = 'unesa/ussc/sensor';

export function cleanTopicPrefix(value: string): string {
  return value.trim().replace(/^\/+|\/+$/g, '') || DEFAULT_TOPIC_PREFIX;
}

export function validateBrokerUrl(value: string): ValidationResult {
  return /^wss?:\/\//i.test(value.trim())
    ? { ok: true }
    : { ok: false, message: 'Masukkan URL ws:// atau wss://' };
}

export function buildTopicPreview(prefix: string): string {
  return `${cleanTopicPrefix(prefix)}/+/state`;
}

export interface WifiCredentials {
  auth: 'psk' | 'enterprise';
  ssid: string;
  password: string;
  username?: string;
  identity?: string;
}

export function validateWifiCredentials(input: WifiCredentials): ValidationResult {
  const ssid = input.ssid.trim();
  const username = input.username?.trim() ?? '';
  const identity = input.identity?.trim() ?? '';
  const password = input.password;

  if (!ssid || !password) return { ok: false, message: 'SSID dan password wajib diisi.' };
  if (input.auth === 'enterprise' && !username) {
    return { ok: false, message: 'Username enterprise wajib diisi.' };
  }
  if ([ssid, username, password, identity].some((value) => /[\r\n]/.test(value))) {
    return { ok: false, message: 'Field tidak boleh berisi baris baru.' };
  }
  if (/\s/.test(ssid)) {
    return { ok: false, message: 'SSID harus satu token tanpa spasi.' };
  }
  if (input.auth === 'enterprise' && [username, password, identity].some((value) => /\s/.test(value))) {
    return {
      ok: false,
      message: 'Untuk keamanan parser serial, field tidak dapat berisi spasi/baris baru.',
    };
  }
  return { ok: true };
}

export function wifiCommand(input: WifiCredentials): string {
  const ssid = input.ssid.trim();
  const username = input.username?.trim() ?? '';
  const identity = input.identity?.trim() ?? '';
  return input.auth === 'enterprise'
    ? `wifi enterprise ${ssid} ${username} ${input.password}${identity ? ` ${identity}` : ''}`
    : `wifi set ${ssid} ${input.password}`;
}

export interface MeshSettings {
  channel: number;
  sensorMs: number;
  beaconMs: number;
}

export function validateMeshSettings(input: MeshSettings): ValidationResult {
  const { channel, sensorMs, beaconMs } = input;
  if (!Number.isInteger(channel) || channel < 1 || channel > 13) {
    return { ok: false, message: 'Channel radio harus 1–13.' };
  }
  if (!Number.isInteger(sensorMs) || sensorMs < 500 || sensorMs > 86_400_000) {
    return { ok: false, message: 'Interval sensor harus 500–86400000 ms.' };
  }
  if (!Number.isInteger(beaconMs) || beaconMs < 100 || beaconMs > 30_000) {
    return { ok: false, message: 'Interval beacon harus 100–30000 ms.' };
  }
  return { ok: true };
}

export function validateActiveWindow(windowMs: number): ValidationResult {
  return Number.isInteger(windowMs) && windowMs >= 200 && windowMs <= 86_400_000
    ? { ok: true }
    : { ok: false, message: 'Active window harus 200..86400000 ms.' };
}

export interface MqttGatewaySettings {
  host: string;
  port: string | number;
  transport: 'tcp' | 'websocket';
  wsPath: string;
  wsTls: 'on' | 'off';
  username: string;
  password: string;
  topicPrefix: string;
}

export function validateMqttGateway(input: MqttGatewaySettings): ValidationResult {
  const host = input.host.trim();
  const port = String(input.port).trim();
  const username = input.username.trim();
  const password = input.password;
  const path = input.wsPath.trim();
  const topicPrefix = input.topicPrefix.trim();

  if (
    !/^(?=.{1,253}$)[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?$/.test(host) ||
    !/^[0-9]{1,5}$/.test(port) ||
    Number(port) < 1 ||
    Number(port) > 65535
  ) {
    return { ok: false, message: 'Host atau port tidak valid.' };
  }
  if (Boolean(username) !== Boolean(password)) {
    return { ok: false, message: 'Isi username dan password keduanya, atau kosongkan keduanya.' };
  }
  if (/\s/.test(username) || /\s/.test(password)) {
    return { ok: false, message: 'Username/password harus token tanpa spasi untuk serial command.' };
  }
  if (
    input.transport === 'websocket' &&
    (!path.startsWith('/') || path.length > 128 || /[\s\\]/.test(path))
  ) {
    return {
      ok: false,
      message: 'Path WebSocket harus diawali /, tanpa spasi/backslash, maksimum 128 karakter.',
    };
  }
  if (
    !/^[A-Za-z0-9_.-]+(?:\/[A-Za-z0-9_.-]+)*$/.test(topicPrefix) ||
    topicPrefix.length > 200
  ) {
    return {
      ok: false,
      message:
        'Prefix topik harus berisi segmen huruf, angka, titik, garis bawah, atau tanda hubung yang dipisahkan /. Maksimum 200 karakter.',
    };
  }
  return { ok: true };
}

export function mqttGatewayCommands(input: MqttGatewaySettings): string[] {
  const host = input.host.trim();
  const username = input.username.trim();
  const password = input.password;
  const commands = [
    `mqtt set ${host} ${String(input.port).trim()}${username ? ` ${username} ${password}` : ''}`,
    `mqtt transport ${input.transport}`,
  ];
  if (input.transport === 'websocket') {
    commands.push(`mqtt tls ${input.wsTls}`, `mqtt path ${input.wsPath.trim()}`);
  }
  commands.push(`mqtt topic ${input.topicPrefix.trim()}`, 'mqtt save');
  return commands;
}
