import { useCallback, useEffect, useRef, useState } from 'react';
import mqtt, { type MqttClient } from 'mqtt';
import { validateBrokerCredentials, validateBrokerUrl } from '../lib/validation';
import { savePreferences } from '../lib/preferences';
import { subscriptionChange } from '../lib/mqttTopics';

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
  const subscribedPrefixRef = useRef('');
  const onMessageRef = useRef(onMessage);
  onMessageRef.current = onMessage;

  useEffect(() => {
    return () => {
      const client = clientRef.current;
      clientRef.current = null;
      subscribedPrefixRef.current = '';
      if (client) {
        try {
          client.end(true);
        } catch {
          /* closing a dead socket is safe to ignore */
        }
      }
    };
  }, []);

  const connect = useCallback((brokerValue: string, prefixValue: string, username = '', password = ''): boolean => {
    const url = brokerValue.trim();
    const validUrl = validateBrokerUrl(url);
    if (!validUrl.ok) {
      setStatus({ ok: false, message: validUrl.message });
      return false;
    }
    const validCredentials = validateBrokerCredentials(username, password);
    if (!validCredentials.ok) {
      setStatus({ ok: false, message: validCredentials.message });
      return false;
    }

    const change = subscriptionChange('', prefixValue)!;
    const prefix = change.prefix;
    prefixRef.current = prefix;
    savePreferences({ broker: url, prefix });

    if (clientRef.current) {
      try {
        clientRef.current.end(true);
      } catch {
        /* ignore */
      }
      clientRef.current = null;
      subscribedPrefixRef.current = '';
    }

    setStatus({ ok: false, message: 'Menghubungkan…' });
    try {
      const activeClient = mqtt.connect(url, {
        clean: true,
        connectTimeout: 10_000,
        reconnectPeriod: 5_000,
        keepalive: 30,
        clientId: `solar-dashboard-${Math.random().toString(16).slice(2, 10)}`,
        ...(username ? { username, password } : {}),
      });
      clientRef.current = activeClient;

      activeClient.on('connect', () => {
        if (clientRef.current !== activeClient) return;
        const subscribedPrefix = prefixRef.current;
        const topicFilter = `${subscribedPrefix}/+/state`;
        activeClient.subscribe(topicFilter, { qos: 0 }, (err) => {
          if (clientRef.current !== activeClient) return;
          if (!err && prefixRef.current !== subscribedPrefix) {
            activeClient.unsubscribe(topicFilter);
            return;
          }
          if (!err) subscribedPrefixRef.current = subscribedPrefix;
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
      activeClient.on('error', (error: Error) => {
        if (clientRef.current === activeClient) {
          const detail = error instanceof Error && error.message ? ` (${error.message})` : '';
          if (activeClient.connected) {
            setStatus({ ok: false, message: `Broker memberi error${detail}; mencoba menghubungkan ulang…` });
          } else {
            setStatus({ ok: false, message: `Koneksi broker gagal${detail}; cek URL, port WebSocket, TLS, dan akses jaringan.` });
          }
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
    const change = subscriptionChange(prefixRef.current, prefixValue);
    if (!change) return;
    prefixRef.current = change.prefix;
    const client = clientRef.current;
    if (client && client.connected) {
      client.subscribe(change.subscribe, { qos: 0 }, (error) => {
        if (error || clientRef.current !== client || prefixRef.current !== change.prefix) return;
        if (change.unsubscribe) client.unsubscribe(change.unsubscribe);
        subscribedPrefixRef.current = change.prefix;
      });
    }
  }, []);

  return { status, connect, subscribePrefix };
}
