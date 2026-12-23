export interface TelemetryFields {
  lux?: number;
  temp?: number;
  battery?: number;
  panel?: number;
  panelVoltage?: number;
}

export interface ParsedMqttReading {
  sourceId: string;
  transmitterId: string;
  data: Record<string, unknown>;
  fields: TelemetryFields;
  sequence?: number | string;
  hop?: number;
  relayed?: boolean;
  rssi?: number;
}

export interface ParsedGatewayReading {
  sourceId: string;
  transmitterId: string;
  data: Record<string, unknown>;
  fields: TelemetryFields;
}

export interface HistoryRow {
  time: number;
  id: string;
  lux: number | null;
  temp: number | null;
  battery: number | null;
  panel: number | null;
  panelVoltage: number | null;
}

export interface NodeReading {
  id: string;
  transmitter: string;
  sequence?: number | string;
  hop?: number;
  relayed?: boolean;
  lux?: number;
  lux_lx?: number;
  battery_v?: number;
  panel_temp_c?: number;
  panel_voltage_v?: number;
  received: number;
  data: Record<string, unknown>;
}

export interface LatestReadings {
  lux?: { value: number; node: string; sequence?: number | string };
  temp?: { value: number; node: string };
  battery?: { value: number; node: string };
  panel?: { value: number; node: string };
  panelVoltage?: { value: number; node: string };
  time?: number;
}

export const MAX_HISTORY = 100;
export const DEDUPE_WINDOW_MS = 5_000;

const TOPIC_NODE = /^[0-9a-f]{12}$/i;
const PAYLOAD_NODE = /^node-[0-9a-f]{12}$/i;

export function normalizeNodeId(value: unknown): string {
  return String(value ?? '').replace(/^node-/i, '').toUpperCase();
}

function numeric(value: unknown): number | undefined {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined;
}

export function parseMqttMessage(topic: string, payload: string): ParsedMqttReading | null {
  let data: unknown;
  try {
    data = JSON.parse(payload);
  } catch {
    return null;
  }
  if (!data || typeof data !== 'object' || Array.isArray(data)) return null;

  const record = data as Record<string, unknown>;
  const topicNode = topic.split('/').at(-2);
  if (typeof topicNode !== 'string' || !TOPIC_NODE.test(topicNode)) return null;

  const fieldPairs = [
    ['lx', 'lux_lx'],
    ['tc', 'battery_temp_c'],
    ['bv', 'battery_v'],
    ['ptc', 'panel_temp_c'],
    ['pv', 'panel_voltage_v'],
  ] as const;

  for (const [short, long] of fieldPairs) {
    const value = record[short] ?? record[long];
    if (value !== undefined && numeric(value) === undefined) return null;
  }

  if (!topic.endsWith('/state')) return null;

  const sourceId =
    typeof record.node === 'string' && PAYLOAD_NODE.test(record.node)
      ? record.node.slice(5).toUpperCase()
      : topicNode.toUpperCase();

  const fields: TelemetryFields = {
    lux: numeric(record.lx ?? record.lux_lx),
    temp: numeric(record.tc ?? record.battery_temp_c),
    battery: numeric(record.bv ?? record.battery_v),
    panel: numeric(record.ptc ?? record.panel_temp_c),
    panelVoltage: numeric(record.pv ?? record.panel_voltage_v),
  };

  return {
    sourceId,
    transmitterId: topicNode.toUpperCase(),
    data: record,
    fields,
    sequence: (record.s ?? record.sequence) as number | string | undefined,
    hop: numeric(record.h ?? record.hop),
    relayed: Boolean(record.rl ?? record.relayed),
    rssi: numeric(record.r),
  };
}

export function parseGatewayLine(line: string): ParsedGatewayReading | null {
  const match = line.match(
    /^\[gateway\] received node=(\S+) seq=(\d+) from=(\S+) rssi=(-?\d+) dBm hop=(\d+) ttl=(\d+)(.*)$/,
  );
  if (!match) return null;

  const sourceId = normalizeNodeId(match[1]);
  const transmitterId = normalizeNodeId(match[3]);
  const rest = match[7] ?? '';
  const lux = rest.match(/ lux=([-\d.]+) lx/);
  const temp = rest.match(/ battery_temp=([-\d.]+) C/);
  const panel = rest.match(/ panel_temp=([-\d.]+) C/);
  const battery = rest.match(/ battery=([-\d.]+) V/);
  const panelVoltage = rest.match(/ panel_voltage=([-\d.]+) V/);

  const data: Record<string, unknown> = {
    s: Number(match[2]),
    h: Number(match[5]),
    r: Number(match[4]),
    node: `node-${sourceId.toLowerCase()}`,
  };
  if (lux) data.lx = Number(lux[1]);
  if (temp) data.tc = Number(temp[1]);
  if (panel) data.ptc = Number(panel[1]);
  if (battery) data.bv = Number(battery[1]);
  if (panelVoltage) data.pv = Number(panelVoltage[1]);

  return {
    sourceId,
    transmitterId,
    data,
    fields: {
      lux: numeric(data.lx),
      temp: numeric(data.tc),
      battery: numeric(data.bv),
      panel: numeric(data.ptc),
      panelVoltage: numeric(data.pv),
    },
  };
}

export function createReadingDeduper(windowMs = DEDUPE_WINDOW_MS, maxEntries = 200) {
  const seen = new Map<string, number>();
  return (key: string, now: number): boolean => {
    if (!key) return false;
    const previous = seen.get(key);
    if (previous !== undefined && now - previous < windowMs) return true;
    seen.set(key, now);
    if (seen.size > maxEntries) {
      const oldest = seen.keys().next().value;
      if (oldest !== undefined) seen.delete(oldest);
    }
    return false;
  };
}

export function readingKey(sourceId: string, sequence: number | string | undefined): string {
  return sequence === undefined || sequence === null ? '' : `${sourceId}:${sequence}`;
}
