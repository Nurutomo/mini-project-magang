import { useCallback, useEffect, useRef, useState } from 'react';
import {
  createReadingDeduper,
  MAX_HISTORY,
  readingKey,
  type HistoryRow,
  type LatestReadings,
  type NodeReading,
} from '../lib/telemetry';

export interface TelemetryData {
  nodes: Record<string, NodeReading>;
  history: HistoryRow[];
  latest: LatestReadings;
  rssi: Record<string, number[]>;
  relays: Record<string, string>;
}

export interface SimState {
  received: number;
  published: number;
  dashboard: number;
  windowOpen: boolean;
  windowKnown: boolean;
}

const EMPTY_SIM: SimState = {
  received: 0,
  published: 0,
  dashboard: 0,
  windowOpen: false,
  windowKnown: false,
};

const EMPTY_DATA: TelemetryData = {
  nodes: {},
  history: [],
  latest: {},
  rssi: {},
  relays: {},
};

function finiteNumber(value: unknown): number | undefined {
  return typeof value === 'number' && Number.isFinite(value) ? value : undefined;
}

export function useTelemetry() {
  const [data, setData] = useState<TelemetryData>(EMPTY_DATA);
  const [sim, setSim] = useState<SimState>(EMPTY_SIM);
  const [simTick, setSimTick] = useState(0);
  const dedupeRef = useRef(createReadingDeduper());
  const simTimerRef = useRef<number | undefined>(undefined);

  useEffect(() => {
    return () => {
      if (simTimerRef.current !== undefined) window.clearTimeout(simTimerRef.current);
    };
  }, []);

  const scheduleSimRefresh = useCallback(() => {
    if (simTimerRef.current !== undefined) window.clearTimeout(simTimerRef.current);
    simTimerRef.current = window.setTimeout(() => {
      simTimerRef.current = undefined;
      setSimTick((value) => value + 1);
    }, 2560);
  }, []);

  const markSimEvent = useCallback(
    (kind: 'received' | 'published' | 'dashboard' | 'window-open' | 'window-close') => {
      const now = performance.now();
      setSim((previous) => {
        if (kind === 'window-open') return { ...previous, windowOpen: true, windowKnown: true };
        if (kind === 'window-close') return { ...previous, windowOpen: false, windowKnown: true };
        return { ...previous, [kind]: now };
      });
      scheduleSimRefresh();
    },
    [scheduleSimRefresh],
  );

  const ingestReading = useCallback(
    (
      sourceId: string,
      transmitterId: string,
      raw: Record<string, unknown>,
      fields: { lux?: number; temp?: number; battery?: number; panel?: number; panelVoltage?: number },
      time = Date.now(),
    ): boolean => {
      const sequence = (raw.s ?? raw.sequence) as number | string | undefined;
      if (dedupeRef.current(readingKey(sourceId, sequence), time)) return false;

      const rssi = finiteNumber(raw.r);
      setData((previous) => {
        const lux = fields.lux;
        const node: NodeReading = {
          ...raw,
          id: sourceId,
          transmitter: transmitterId,
          received: time,
          lux_lx: lux,
          lux,
          sequence,
          hop: finiteNumber(raw.h) ?? finiteNumber(raw.hop),
          relayed: Boolean(raw.rl ?? raw.relayed),
          data: raw,
        };

        const historyRow: HistoryRow = {
          time,
          id: sourceId,
          lux: Number.isFinite(lux) ? (lux as number) : null,
          temp: Number.isFinite(fields.temp) ? (fields.temp as number) : null,
          battery: Number.isFinite(fields.battery) ? (fields.battery as number) : null,
          panel: Number.isFinite(fields.panel) ? (fields.panel as number) : null,
          panelVoltage: Number.isFinite(fields.panelVoltage) ? (fields.panelVoltage as number) : null,
        };
        const history = [...previous.history, historyRow];
        if (history.length > MAX_HISTORY) history.shift();

        const latest: LatestReadings = { ...previous.latest };
        if (Number.isFinite(lux)) latest.lux = { value: lux as number, node: sourceId, sequence };
        if (Number.isFinite(fields.temp)) latest.temp = { value: fields.temp as number, node: sourceId };
        if (Number.isFinite(fields.battery)) {
          latest.battery = { value: fields.battery as number, node: sourceId };
        }
        if (Number.isFinite(fields.panel)) latest.panel = { value: fields.panel as number, node: sourceId };
        if (Number.isFinite(fields.panelVoltage)) {
          latest.panelVoltage = { value: fields.panelVoltage as number, node: sourceId };
        }
        latest.time = time;

        const rssiNext = { ...previous.rssi };
        if (
          transmitterId &&
          rssi !== undefined &&
          rssi > -120 &&
          rssi < 0
        ) {
          const samples = [...(rssiNext[transmitterId] ?? []), rssi];
          if (samples.length > 7) samples.shift();
          rssiNext[transmitterId] = samples;
        }

        const relays = { ...previous.relays };
        if (sourceId && transmitterId && sourceId !== transmitterId) relays[sourceId] = transmitterId;

        return {
          nodes: { ...previous.nodes, [sourceId]: node },
          history,
          latest,
          rssi: rssiNext,
          relays,
        };
      });
      return true;
    },
    [],
  );

  return {
    data,
    sim,
    simTick,
    ingestReading,
    markSimEvent,
  };
}
