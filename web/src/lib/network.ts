export const NETWORK_WIDTH = 560;
export const NETWORK_HEIGHT = 400;
const NETWORK_TX_DBM = -59;
const NETWORK_PATH_LOSS = 2;
const NETWORK_MIN_METERS = 0.5;
const NETWORK_MAX_METERS = 60;

export interface NetworkPoint {
  id: string;
  rssi: number;
  dist: number;
  angle: number;
  x: number;
  y: number;
}

export interface NetworkLayout {
  measured: NetworkPoint[];
  relayOnly: Array<{ sourceId: string; transmitterId: string; point: NetworkPoint }>;
  positions: Map<string, NetworkPoint>;
}

export function rssiToMeters(rssi: number): number {
  const distance = 10 ** ((NETWORK_TX_DBM - rssi) / (10 * NETWORK_PATH_LOSS));
  return Math.min(NETWORK_MAX_METERS, Math.max(NETWORK_MIN_METERS, distance));
}

export function median(values: number[]): number {
  const sorted = [...values].sort((a, b) => a - b);
  return sorted[Math.floor(sorted.length / 2)];
}

export function nodeAngle(id: string): number {
  let hash = 0;
  for (const char of id) hash = (hash * 31 + char.charCodeAt(0)) >>> 0;
  return ((hash % 360) * Math.PI) / 180;
}

export function computeNetworkLayout(
  rssiSamples: Record<string, number[]>,
  relays: Record<string, string>,
  width = NETWORK_WIDTH,
  height = NETWORK_HEIGHT,
): NetworkLayout {
  const centerX = width / 2;
  const centerY = height / 2;
  const maxRadius = 165;
  const padding = 34;
  const measured = Object.entries(rssiSamples)
    .filter(([, samples]) => samples.length > 0)
    .map(([id, samples]) => {
      const rssi = median(samples);
      return { id, rssi, dist: rssiToMeters(rssi) };
    });

  const maxDistance = Math.max(1, ...measured.map((node) => node.dist));
  const scale = (maxRadius - padding) / maxDistance;
  const positions = new Map<string, NetworkPoint>();

  const points: NetworkPoint[] = measured.map((node) => {
    const angle = nodeAngle(node.id);
    const radius = padding + node.dist * scale;
    const point = {
      ...node,
      angle,
      x: centerX + Math.cos(angle) * radius,
      y: centerY + Math.sin(angle) * radius,
    };
    positions.set(node.id, point);
    return point;
  });

  const relayOnly: NetworkLayout['relayOnly'] = [];
  for (const [sourceId, transmitterId] of Object.entries(relays)) {
    if (positions.has(sourceId)) continue;
    const base = positions.get(transmitterId);
    if (!base) continue;
    const angle = nodeAngle(sourceId);
    const point: NetworkPoint = {
      id: sourceId,
      rssi: Number.NaN,
      dist: Number.NaN,
      angle,
      x: base.x + Math.cos(angle) * 26,
      y: base.y + Math.sin(angle) * 26,
    };
    positions.set(sourceId, point);
    relayOnly.push({ sourceId, transmitterId, point });
  }

  return { measured: points, relayOnly, positions };
}
