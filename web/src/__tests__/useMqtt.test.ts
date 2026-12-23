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

    act(() => result.current.connect('wss://test.mosquitto.org:8081', 'unesa/ussc/sensor'));
    expect(mockConnect).toHaveBeenCalledOnce();
    act(() => client.handlers.get('connect')?.());
    expect(client.subscribe).toHaveBeenCalledWith('unesa/ussc/sensor/+/state', { qos: 0 }, expect.any(Function));
    expect(result.current.status.ok).toBe(true);
  });

  it('switches prefix by subscribing to the new filter then unsubscribing the old one', () => {
    const client = fakeClient();
    mockConnect.mockReturnValue(client);
    const { result } = renderHook(() => useMqtt(vi.fn()));

    act(() => result.current.connect('wss://test.mosquitto.org:8081', 'lab/old'));
    act(() => client.handlers.get('connect')?.());
    act(() => result.current.subscribePrefix('lab/new'));

    expect(client.subscribe).toHaveBeenLastCalledWith('lab/new/+/state', { qos: 0 }, expect.any(Function));
    expect(client.unsubscribe).toHaveBeenCalledWith('lab/old/+/state');
  });
});
