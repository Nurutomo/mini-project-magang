import { afterEach, describe, expect, it } from 'vitest';
import { SerialSession, type SerialState } from './serialSession';

class FakePort implements SerialPort {
  readable: ReadableStream<Uint8Array> | null = null;
  writable: WritableStream<Uint8Array> | null = null;
  readonly written: string[] = [];
  readonly opens: number[] = [];
  closes = 0;
  private controller: ReadableStreamDefaultController<Uint8Array> | null = null;

  getInfo(): SerialPortInfo {
    return { usbVendorId: 0x303a, usbProductId: 0x1001 };
  }

  async open(options: { baudRate: number }): Promise<void> {
    this.opens.push(options.baudRate);
    this.readable = new ReadableStream<Uint8Array>({
      start: (controller) => {
        this.controller = controller;
      },
      cancel: () => {
        this.controller = null;
      },
    });
    this.writable = new WritableStream<Uint8Array>({
      write: (chunk) => {
        this.written.push(new TextDecoder().decode(chunk));
      },
    });
  }

  async close(): Promise<void> {
    this.closes += 1;
    this.readable = null;
    this.writable = null;
    this.controller = null;
  }

  push(text: string): void {
    this.controller?.enqueue(new TextEncoder().encode(text));
  }
}

async function waitFor(predicate: () => boolean, timeoutMs = 1000): Promise<void> {
  const started = Date.now();
  while (!predicate()) {
    if (Date.now() - started > timeoutMs) throw new Error('waitFor timed out');
    await new Promise((resolve) => setTimeout(resolve, 5));
  }
}

const originalNavigator = Object.getOwnPropertyDescriptor(globalThis, 'navigator');
let activeSession: SerialSession | null = null;

function installSerial(port: FakePort): void {
  const serial = new EventTarget() as EventTarget & {
    getPorts(): Promise<SerialPort[]>;
    requestPort(): Promise<SerialPort>;
  };
  serial.getPorts = async () => [port];
  serial.requestPort = async () => port;
  Object.defineProperty(globalThis, 'navigator', { value: { serial }, configurable: true });
}

afterEach(() => {
  activeSession?.dispose();
  activeSession = null;
  if (originalNavigator) Object.defineProperty(globalThis, 'navigator', originalNavigator);
  else delete (globalThis as { navigator?: Navigator }).navigator;
});

describe('SerialSession', () => {
  it('streams raw complete lines and forwards terminal data', async () => {
    const port = new FakePort();
    installSerial(port);
    const lines: string[] = [];
    const data: string[] = [];
    let state: SerialState = { connected: false, keepAlive: false, paused: false };
    activeSession = new SerialSession(
      {
        onLine: (line) => lines.push(line),
        onData: (text) => data.push(text),
        onStatus: () => {},
        onStateChange: (next) => {
          state = next;
        },
      },
      () => 115200,
    );

    await activeSession.autoConnect();
    await waitFor(() => state.connected);
    expect(port.opens).toEqual([115200]);

    port.push('hello wor');
    port.push('ld\r\nsecond line\nthird');
    await waitFor(() => lines.length === 2);
    expect(lines).toEqual(['hello world', 'second line']);
    expect(data.join('')).toBe('hello world\r\nsecond line\nthird');

    port.push(' line\n');
    await waitFor(() => lines.length === 3);
    expect(lines[2]).toBe('third line');
  });

  it('writes newline-delimited commands and rejects embedded newlines', async () => {
    const port = new FakePort();
    installSerial(port);
    let state: SerialState = { connected: false, keepAlive: false, paused: false };
    activeSession = new SerialSession(
      {
        onLine: () => {},
        onData: () => {},
        onStatus: () => {},
        onStateChange: (next) => {
          state = next;
        },
      },
      () => 9600,
    );
    await activeSession.autoConnect();
    await waitFor(() => state.connected);

    await activeSession.send(['wifi scan', 'wifi save']);
    expect(port.written).toEqual(['wifi scan\nwifi save\n']);
    await expect(activeSession.send(['wifi set a\nb'])).rejects.toThrow('baris baru');
    expect(port.written).toHaveLength(1);
  });

  it('hands the same port to flashing and resumes reading afterwards', async () => {
    const port = new FakePort();
    installSerial(port);
    const lines: string[] = [];
    let state: SerialState = { connected: false, keepAlive: false, paused: false };
    activeSession = new SerialSession(
      {
        onLine: (line) => lines.push(line),
        onData: () => {},
        onStatus: () => {},
        onStateChange: (next) => {
          state = next;
        },
      },
      () => 115200,
    );
    await activeSession.autoConnect();
    await waitFor(() => state.connected);

    const handed = await activeSession.pauseForFlash();
    expect(handed).toBe(port);
    expect(state.paused).toBe(true);
    expect(state.connected).toBe(false);
    expect(port.readable).toBeNull();

    await port.open({ baudRate: 115200 });
    await activeSession.resumeAfterFlash(handed);
    await waitFor(() => state.connected);
    port.push('after flash\n');
    await waitFor(() => lines.length === 1);
    expect(lines[0]).toBe('after flash');
  });

  it('fails send with a visible error when the serial port is disconnected', async () => {
    const port = new FakePort();
    installSerial(port);
    activeSession = new SerialSession(
      {
        onLine: () => {},
        onData: () => {},
        onStatus: () => {},
        onStateChange: () => {},
      },
      () => 115200,
    );
    await expect(activeSession.send(['help'])).rejects.toThrow('Sambungkan serial');
  });
});
