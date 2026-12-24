// @vitest-environment happy-dom
import { afterEach, describe, expect, it, vi } from 'vitest';
import { act, cleanup, renderHook } from '@testing-library/react';
import { useMqtt } from '../hooks/useMqtt';

const mockConnect = vi.hoisted(() => vi.fn());
vi.mock('mqtt', () => ({ default: { connect: mockConnect } }));

interface FakeClient {
  connected: boolean;
  handlers: Map<string, (...args: unknown[]) => void>;
  subscribe: ReturnType<typeof vi.fn>;
  unsubscribe: ReturnType<typeof vi.fn>;
  end: ReturnType<typeof vi.fn>;
  on: (event: string, handler: (...args: unknown[]) => void) => FakeClient;
}

function fakeClient(): FakeClient {
  const client: FakeClient = {
    connected: true,
    handlers: new Map(),
    subscribe: vi.fn((_filter, _options, callback) => callback?.(null)),
    unsubscribe: vi.fn((_filter, callback) => callback?.(null)),
    end: vi.fn(),
    on(event, handler) {
      this.handlers.set(event, handler);
      return this;
    },
  };
  return client;
}

afterEach(() => {
  cleanup();
  vi.clearAllMocks();
});

describe('useMqtt', () => {
  it('connects with default settings immediately and uses them when subscribing', () => {
    const client = fakeClient();
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://broker.emqx.io:8084/mqtt', 'unesa/ussc/sensor'));
    expect(mockConnect).toHaveBeenCalledOnce();
    act(() => client.handlers.get('connect')?.());
    expect(client.subscribe).toHaveBeenCalledWith('unesa/ussc/sensor/+/state', { qos: 0 }, expect.any(Function));
    expect(result.current.status.ok).toBe(true);
  });

  it('passes optional credentials to the MQTT client without persisting them', () => {
    const client = fakeClient();
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://broker.emqx.io:8084/mqtt', 'lab/topic', 'user-one', 'password-one'));

    expect(mockConnect).toHaveBeenCalledWith('wss://broker.emqx.io:8084/mqtt', expect.objectContaining({
      username: 'user-one',
      password: 'password-one',
    }));
    expect(localStorage.getItem('solar-node-prefs')).not.toContain('password-one');
  });

  it('keeps transient broker errors in retry status after a socket opens', () => {
    const client = fakeClient();
    client.connected = true;
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://broker.emqx.io:8084/mqtt', 'lab/topic'));
    act(() => client.handlers.get('error')?.(new Error('keepalive timeout')));

    expect(result.current.status.ok).toBe(false);
    expect(result.current.status.message).toContain('Broker memberi error');
    expect(result.current.status.message).toContain('keepalive timeout');
  });

  it('shows the broker error detail and suggests endpoint checks', () => {
    const client = fakeClient();
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://broker.emqx.io:8084/mqtt', 'unesa/ussc/sensor'));
    act(() => client.handlers.get('error')?.(new Error('socket timeout')));

    expect(result.current.status.ok).toBe(false);
    expect(result.current.status.message).toContain('socket timeout');
    expect(result.current.status.message).toContain('mencoba menghubungkan ulang');
  });

  it('switches prefix by subscribing to the new filter then unsubscribing the old one', () => {
    const client = fakeClient();
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://broker.emqx.io:8084/mqtt', 'lab/old'));
    act(() => client.handlers.get('connect')?.());
    act(() => result.current.subscribePrefix('lab/new'));

    expect(client.subscribe).toHaveBeenLastCalledWith('lab/new/+/state', { qos: 0 }, expect.any(Function));
    expect(client.unsubscribe).toHaveBeenCalledWith('lab/old/+/state');
  });
});
