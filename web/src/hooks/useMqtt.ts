import { useCallback, useEffect, useRef, useState } from 'react';
import mqtt, { type MqttClient } from 'mqtt';
import { cleanTopicPrefix, validateBrokerUrl } from '../lib/validation';
import { savePreferences } from '../lib/preferences';

export interface ConnectionStatus {
  ok: boolean;
  message: string;
}

export function useMqtt(onMessage: (topic: string, payload: string) => void) {
  const [status, setStatus] = useState<ConnectionStatus>({
    ok: false,
    message: 'Belum terhubung',
  });
  const clientRef = useRef<MqttClient | null>(null);
  const prefixRef = useRef('');
  const onMessageRef = useRef(onMessage);
  onMessageRef.current = onMessage;

  useEffect(() => {
    return () => {
      const client = clientRef.current;
      clientRef.current = null;
      if (client) {
        try {
          client.end(true);
        } catch {
          /* closing a dead socket is safe to ignore */
        }
      }
    };
  }, []);

  const connect = useCallback((brokerValue: string, prefixValue: string): boolean => {
    const url = brokerValue.trim();
    const validUrl = validateBrokerUrl(url);
    if (!validUrl.ok) {
      setStatus({ ok: false, message: validUrl.message });
      return false;
    }

    const prefix = cleanTopicPrefix(prefixValue);
    prefixRef.current = prefix;
    savePreferences({ broker: url, prefix });

    if (clientRef.current) {
      try {
        clientRef.current.end(true);
      } catch {
        /* ignore */
      }
      clientRef.current = null;
    }

    setStatus({ ok: false, message: 'Menghubungkan…' });
    try {
      const activeClient = mqtt.connect(url, {
        clean: true,
        connectTimeout: 10_000,
        reconnectPeriod: 5_000,
        keepalive: 30,
        clientId: `solar-dashboard-${Math.random().toString(16).slice(2, 10)}`,
      });
      clientRef.current = activeClient;

      activeClient.on('connect', () => {
        if (clientRef.current !== activeClient) return;
        activeClient.subscribe(`${prefixRef.current}/+/state`, { qos: 0 }, (err) => {
          if (clientRef.current !== activeClient) return;
          setStatus({
            ok: !err,
            message: err ? 'Gagal berlangganan topik' : 'Broker terhubung',
          });
        });
      });
      activeClient.on('reconnect', () => {
        if (clientRef.current === activeClient) {
          setStatus({ ok: false, message: 'Mencoba menghubungkan ulang…' });
        }
      });
      activeClient.on('offline', () => {
        if (clientRef.current === activeClient) {
          setStatus({ ok: false, message: 'Broker offline; menunggu koneksi…' });
        }
      });
      activeClient.on('close', () => {
        if (clientRef.current === activeClient) {
          setStatus({ ok: false, message: 'Koneksi terputus; mencoba ulang…' });
        }
      });
      activeClient.on('error', () => {
        if (clientRef.current === activeClient) {
          setStatus({ ok: false, message: 'Koneksi broker gagal; mencoba ulang…' });
        }
      });
      activeClient.on('message', (topic, payload) => {
        onMessageRef.current(topic, payload.toString());
      });
      return true;
    } catch {
      setStatus({ ok: false, message: 'URL atau konfigurasi broker tidak valid' });
      return false;
    }
  }, []);

  const subscribePrefix = useCallback((prefixValue: string) => {
    const prefix = cleanTopicPrefix(prefixValue);
    prefixRef.current = prefix;
    const client = clientRef.current;
    if (client && client.connected) {
      client.subscribe(`${prefix}/+/state`, { qos: 0 });
    }
  }, []);

  return { status, connect, subscribePrefix };
}
