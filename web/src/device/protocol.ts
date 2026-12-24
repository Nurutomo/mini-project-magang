export interface FirmwareTarget {
  id: string;
  label: string;
  chipFamily: 'ESP32' | 'ESP32-C3';
}

export const FIRMWARE_TARGETS: FirmwareTarget[] = [
  { id: 'gateway-esp32c3', label: 'Gateway + OLED · ESP32-C3', chipFamily: 'ESP32-C3' },
  { id: 'gateway-esp32classic', label: 'Gateway + OLED · ESP32 klasik', chipFamily: 'ESP32' },
  { id: 'sensor-relay-esp32c3', label: 'Sensor + relay · ESP32-C3', chipFamily: 'ESP32-C3' },
  { id: 'sensor-relay-esp32classic', label: 'Sensor + relay · ESP32 klasik', chipFamily: 'ESP32' },
];

export const FLASH_BAUD_RATES = [115200, 230400, 460800, 921600];

export type FirmwareRole = 'gateway' | 'sensor-relay';

export function firmwareChipFamily(detected: string): FirmwareTarget['chipFamily'] | null {
  if (firmwareChipMatches(detected, 'ESP32-C3')) return 'ESP32-C3';
  if (firmwareChipMatches(detected, 'ESP32')) return 'ESP32';
  return null;
}

export function firmwareTargetForSelection(role: FirmwareRole | null, chipFamily: FirmwareTarget['chipFamily'] | null): FirmwareTarget | null {
  if ((role !== 'gateway' && role !== 'sensor-relay') || !chipFamily) return null;
  return FIRMWARE_TARGETS.find((target) => target.id === `${role}-${chipFamily === 'ESP32-C3' ? 'esp32c3' : 'esp32classic'}`) ?? null;
}

export function firmwareChipMatches(detected: string, expected: FirmwareTarget['chipFamily']): boolean {
  const value = detected.trim().toUpperCase();
  if (expected === 'ESP32-C3') return /^ESP32-C3(?:\s|$)/.test(value);
  return /^ESP32(?:-D0WD[A-Z0-9]*|-S0WD[A-Z0-9]*|-PICO-[A-Z0-9-]+|-U4WDH)(?:-V\d+)?(?:\s|$)/.test(value) || /^ESP32$/.test(value);
}

export function validFlashBaud(value: number): boolean {
  return Number.isInteger(value) && value >= 9600 && value <= 2000000;
}

export function splitSerialLines(pending: string, chunk: string): { lines: string[]; pending: string } {
  const parts = `${pending}${chunk}`.split(/\r?\n/);
  const rest = parts.pop() ?? '';
  return { lines: parts, pending: rest };
}

export interface FirmwareManifestPart {
  path: string;
  offset: number;
}

export function parseFirmwareManifest(
  manifest: unknown,
  target: FirmwareTarget,
): { ok: true; parts: FirmwareManifestPart[] } | { ok: false; message: string } {
  if (!manifest || typeof manifest !== 'object') return { ok: false, message: 'Manifest firmware tidak sesuai atau tidak valid' };
  const builds = (manifest as { builds?: unknown }).builds;
  const build = Array.isArray(builds) ? (builds[0] as Record<string, unknown> | undefined) : undefined;
  if (!build || build.chipFamily !== target.chipFamily || !Array.isArray(build.parts) || build.parts.length !== 3) {
    return { ok: false, message: 'Manifest firmware tidak sesuai atau tidak valid' };
  }
  const parts: FirmwareManifestPart[] = [];
  for (const part of build.parts) {
    if (!part || typeof part !== 'object') return { ok: false, message: 'Path/offset firmware tidak valid' };
    const { path, offset } = part as { path?: unknown; offset?: unknown };
    if (typeof path !== 'string' || !path || typeof offset !== 'number' || !Number.isInteger(offset) || offset < 0) {
      return { ok: false, message: 'Path/offset firmware tidak valid' };
    }
    parts.push({ path, offset });
  }
  return { ok: true, parts };
}

export function resolveFirmwarePartUrl(baseUrl: URL, path: string, origin: string): string | null {
  try {
    const url = new URL(path, baseUrl);
    if (url.origin !== origin) return null;
    return url.href;
  } catch {
    return null;
  }
}

export interface WifiScanNetwork {
  ssid: string;
  rssi: number;
  channel: number;
  auth?: string;
  secure?: boolean;
}

export function parseWifiScanLine(line: string): WifiScanNetwork | null {
  if (!line.startsWith('WIFI_SCAN_JSON:')) return null;
  try {
    const value: unknown = JSON.parse(line.slice('WIFI_SCAN_JSON:'.length));
    if (!value || typeof value !== 'object' || Array.isArray(value)) return null;
    const network = value as Record<string, unknown>;
    if (
      typeof network.ssid !== 'string' ||
      typeof network.rssi !== 'number' ||
      !Number.isFinite(network.rssi) ||
      typeof network.channel !== 'number' ||
      !Number.isFinite(network.channel)
    ) {
      return null;
    }
    return {
      ssid: network.ssid,
      rssi: network.rssi,
      channel: network.channel,
      auth: typeof network.auth === 'string' ? network.auth : undefined,
      secure: typeof network.secure === 'boolean' ? network.secure : undefined,
    };
  } catch {
    return null;
  }
}

export function wifiNetworkLabel(network: WifiScanNetwork): string {
  const security = network.auth || (network.secure ? 'terkunci' : 'terbuka');
  return `${network.ssid || '(SSID tersembunyi)'} · ${network.rssi} dBm · kanal ${network.channel} · ${security}`;
}

export function wifiScanAuth(network: WifiScanNetwork): 'psk' | 'enterprise' | null {
  if (typeof network.auth !== 'string') return null;
  return network.auth.toLowerCase().includes('enterprise') ? 'enterprise' : 'psk';
}

export interface MeshConfigFields {
  channel: string;
  sensorMs: string;
  beaconMs: string;
  windowMs: string;
}

export function parseMeshConfig(line: string): MeshConfigFields | null {
  if (!line.startsWith('[mesh] channel=')) return null;
  const match = line.match(/channel=(\d+) sensor_interval_ms=(\d+) beacon_interval_ms=(\d+) active_window_ms=(\d+)/);
  if (!match) return null;
  return { channel: match[1], sensorMs: match[2], beaconMs: match[3], windowMs: match[4] };
}

export function meshStatusForLine(line: string): { text: string; error: boolean } | null {
  if (!line.startsWith('[mesh]')) return null;
  if (/failed|invalid|usage|conflict|must be|out of range/i.test(line)) return { text: line, error: true };
  if (/saved/i.test(line)) return { text: `${line}; reboot gateway dan nodes untuk menerapkan.`, error: false };
  return { text: line, error: false };
}
