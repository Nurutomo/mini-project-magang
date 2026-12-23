import { splitSerialLines } from './protocol';

export interface SerialState {
  connected: boolean;
  keepAlive: boolean;
  paused: boolean;
}

export interface SerialSessionEvents {
  onLine(line: string): void;
  onData(text: string): void;
  onStatus(message: string, error?: boolean): void;
  onStateChange(state: SerialState): void;
}

const RECONNECT_MIN_MS = 1000;
const RECONNECT_MAX_MS = 5000;

export class SerialSession {
  private port: SerialPort | null = null;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private readLoop: Promise<void> | null = null;
  private keepAlive = false;
  private paused = false;
  private disposed = false;
  private generation = 0;
  private info: SerialPortInfo | null = null;
  private retryTimer: ReturnType<typeof setTimeout> | null = null;
  private retryDelay = RECONNECT_MIN_MS;
  private writeQueue: Promise<void> = Promise.resolve();

  constructor(
    private readonly events: SerialSessionEvents,
    private readonly getBaudRate: () => number,
  ) {
    if (this.supported()) {
      navigator.serial.addEventListener('disconnect', this.handleDisconnect);
      navigator.serial.addEventListener('connect', this.handleConnect);
    }
  }

  supported(): boolean {
    return typeof navigator !== 'undefined' && 'serial' in navigator;
  }

  isConnected(): boolean {
    return this.keepAlive && !this.paused && Boolean(this.port?.readable);
  }

  dispose(): void {
    this.disposed = true;
    this.keepAlive = false;
    ++this.generation;
    this.clearRetryTimer();
    if (this.supported()) {
      navigator.serial.removeEventListener('disconnect', this.handleDisconnect);
      navigator.serial.removeEventListener('connect', this.handleConnect);
    }
    void this.closeReader().then(() => this.closePort(this.port));
  }

  async autoConnect(): Promise<void> {
    if (!this.supported() || this.keepAlive || this.paused || this.disposed) return;
    this.keepAlive = true;
    this.emitState();
    this.events.onStatus('Memeriksa port gateway USB tersimpan…');
    try {
      const port = await this.findSerialPort();
      if (this.disposed || !this.keepAlive) return;
      if (!port) {
        this.keepAlive = false;
        this.emitState();
        this.events.onStatus(
          'Belum ada port USB tersimpan. Klik “Sambungkan serial” sekali; setelah itu halaman memeriksa dan menyambung ulang otomatis.',
        );
        return;
      }
      await this.startSerial(port);
    } catch (error) {
      this.keepAlive = false;
      this.emitState();
      this.events.onStatus(`Pemeriksaan USB gagal: ${errorText(error)}`, true);
    }
  }

  async connect(): Promise<void> {
    if (!this.supported()) {
      this.events.onStatus('Web Serial perlu Chrome/Edge desktop lewat HTTPS pada GitHub Pages.', true);
      return;
    }
    try {
      const port = await navigator.serial.requestPort();
      if (this.disposed) return;
      await this.startSerial(port);
    } catch (error) {
      this.events.onStatus(`Port gateway tidak dipilih: ${errorText(error)}`, true);
    }
  }

  async disconnect(): Promise<void> {
    this.keepAlive = false;
    ++this.generation;
    this.clearRetryTimer();
    this.retryDelay = RECONNECT_MIN_MS;
    const port = this.port;
    this.port = null;
    await this.closeReader();
    await this.closePort(port);
    this.emitState();
    this.events.onStatus('Serial diputus.');
  }

  async send(commands: string[]): Promise<void> {
    if (!this.isConnected()) throw new Error('Sambungkan serial gateway terlebih dahulu.');
    if (commands.some((command) => /[\r\n]/.test(command))) {
      throw new Error('Field tidak boleh berisi baris baru.');
    }
    await this.enqueueWrite(`${commands.join('\n')}\n`);
  }

  async writeRaw(text: string): Promise<void> {
    if (!this.isConnected()) return;
    await this.enqueueWrite(text);
  }

  async pauseForFlash(): Promise<SerialPort> {
    if (!this.port) throw new Error('Sambungkan serial dan pilih port terlebih dahulu.');
    if (this.paused) throw new Error('Upload sedang berjalan.');
    this.paused = true;
    ++this.generation;
    this.clearRetryTimer();
    await this.closeReader();
    await this.closePort(this.port);
    this.emitState();
    return this.port;
  }

  async resumeAfterFlash(port: SerialPort): Promise<void> {
    this.paused = false;
    if (this.disposed || !this.keepAlive || this.port !== port) {
      this.emitState();
      return;
    }
    try {
      const generation = ++this.generation;
      await this.prepareSerialPort(port);
      if (this.disposed || !this.keepAlive || this.paused || this.generation !== generation) return;
      this.info = port.getInfo();
      await port.open({ baudRate: this.getBaudRate() });
      this.retryDelay = RECONNECT_MIN_MS;
      this.emitState();
      this.events.onStatus('Serial tersambung kembali; auto-reconnect aktif.');
      this.readLoop = this.readSerial(port, generation);
    } catch (error) {
      this.events.onStatus(`Serial belum tersedia setelah flash: ${errorText(error)}; memeriksa ulang…`, true);
      this.emitState();
      this.scheduleSerialReconnect();
    }
  }

  private emitState(): void {
    this.events.onStateChange({
      connected: this.isConnected(),
      keepAlive: this.keepAlive,
      paused: this.paused,
    });
  }

  private async startSerial(port: SerialPort): Promise<void> {
    if (this.disposed) return;
    this.port = port;
    this.keepAlive = true;
    this.paused = false;
    try {
      const generation = ++this.generation;
      await this.prepareSerialPort(port);
      if (this.disposed || this.generation !== generation) return;
      this.info = port.getInfo();
      await port.open({ baudRate: this.getBaudRate() });
      this.retryDelay = RECONNECT_MIN_MS;
      this.emitState();
      this.events.onStatus('Serial monitor terhubung; auto-reconnect aktif.');
      this.readLoop = this.readSerial(port, generation);
    } catch (error) {
      this.events.onStatus(`Gagal membuka serial: ${errorText(error)}; memeriksa ulang…`, true);
      this.emitState();
      this.scheduleSerialReconnect();
    }
  }

  private async readSerial(port: SerialPort, generation: number): Promise<void> {
    let pending = '';
    while (this.keepAlive && !this.paused && this.port === port && this.generation === generation && port.readable) {
      let reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
      try {
        reader = port.readable.getReader();
        this.reader = reader;
        const decoder = new TextDecoder();
        while (this.keepAlive && !this.paused && this.port === port && this.generation === generation) {
          const { value, done } = await reader.read();
          if (done) break;
          if (!value) continue;
          const text = decoder.decode(value, { stream: true });
          this.events.onData(text);
          const split = splitSerialLines(pending, text);
          pending = split.pending;
          for (const line of split.lines) {
            if (this.paused || this.disposed) break;
            this.events.onLine(line.endsWith('\r') ? line.slice(0, -1) : line);
          }
        }
      } catch (error) {
        if (this.keepAlive && !this.paused && this.generation === generation) {
          this.events.onStatus(`Serial read: ${errorText(error)}`, true);
        }
      } finally {
        if (reader) {
          try {
            reader.releaseLock();
          } catch {
            // Reader already released by cancellation.
          }
        }
        if (this.reader === reader) this.reader = null;
      }
      if (!this.keepAlive || this.paused || this.port !== port || this.generation !== generation) break;
      await new Promise((resolve) => setTimeout(resolve, 120));
    }
    if (this.keepAlive && !this.paused && this.port === port && this.generation === generation) {
      this.events.onStatus('Koneksi serial hilang; memeriksa USB…');
      this.emitState();
      this.scheduleSerialReconnect();
    }
  }

  private async findSerialPort(): Promise<SerialPort | null> {
    try {
      const ports = await navigator.serial.getPorts();
      if (!ports.length) return null;
      return ports.find((port) => this.sameSerialInfo(port.getInfo())) ?? ports[0];
    } catch {
      return null;
    }
  }

  private sameSerialInfo(info: SerialPortInfo | null | undefined): boolean {
    if (!this.info || !info) return false;
    return info.usbVendorId === this.info.usbVendorId && info.usbProductId === this.info.usbProductId;
  }

  private async closeReader(): Promise<void> {
    if (this.reader) {
      try {
        await this.reader.cancel();
      } catch {
        // Port may already be gone.
      }
    }
    if (this.readLoop) {
      await Promise.race([this.readLoop, new Promise((resolve) => setTimeout(resolve, 400))]);
    }
    if (this.reader) {
      try {
        this.reader.releaseLock();
      } catch {
        // Reader already released.
      }
      this.reader = null;
    }
    this.readLoop = null;
  }

  private async closePort(port: SerialPort | null): Promise<void> {
    if (!port) return;
    if (port.readable || port.writable) {
      try {
        await Promise.race([port.close(), new Promise((resolve) => setTimeout(resolve, 400))]);
      } catch {
        // Port may already be closed.
      }
    }
  }

  private async prepareSerialPort(port: SerialPort): Promise<void> {
    await this.closeReader();
    await this.closePort(port);
  }

  private clearRetryTimer(): void {
    if (this.retryTimer) {
      clearTimeout(this.retryTimer);
      this.retryTimer = null;
    }
  }

  private scheduleSerialReconnect(): void {
    if (!this.keepAlive || this.paused || this.disposed || this.retryTimer) return;
    this.retryTimer = setTimeout(async () => {
      this.retryTimer = null;
      if (!this.keepAlive || this.paused || this.disposed) return;
      try {
        const port = (await this.findSerialPort()) ?? this.port;
        if (!port) {
          this.events.onStatus('Gateway USB belum terdeteksi; memeriksa ulang…');
          this.emitState();
          this.scheduleSerialReconnect();
          return;
        }
        const generation = ++this.generation;
        await this.prepareSerialPort(port);
        if (this.disposed || !this.keepAlive || this.paused || this.generation !== generation) return;
        this.info = port.getInfo();
        await port.open({ baudRate: this.getBaudRate() });
        this.port = port;
        this.retryDelay = RECONNECT_MIN_MS;
        this.emitState();
        this.events.onStatus('Serial tersambung kembali; auto-reconnect aktif.');
        this.readLoop = this.readSerial(port, generation);
      } catch {
        this.events.onStatus('Gateway USB belum tersedia; memeriksa ulang…');
        this.emitState();
        this.scheduleSerialReconnect();
      }
    }, this.retryDelay);
    this.retryDelay = Math.min(RECONNECT_MAX_MS, this.retryDelay * 2);
  }

  private enqueueWrite(text: string): Promise<void> {
    const task = this.writeQueue.then(async () => {
      const port = this.port;
      if (!this.keepAlive || this.paused || !port?.writable) {
        throw new Error('Sambungkan serial gateway terlebih dahulu.');
      }
      const writer = port.writable.getWriter();
      try {
        await writer.write(new TextEncoder().encode(text));
      } finally {
        try {
          writer.releaseLock();
        } catch {
          // Writer already released.
        }
      }
    });
    this.writeQueue = task.catch(() => undefined);
    return task;
  }

  private readonly handleDisconnect = (event: Event): void => {
    const port = (event as Event & { port?: SerialPort }).port;
    if (!this.keepAlive || this.paused || !port) return;
    if (this.port === port || this.sameSerialInfo(port.getInfo())) {
      this.port = null;
      ++this.generation;
      void this.closeReader();
      this.events.onStatus('Board terlepas; memeriksa USB…');
      this.emitState();
      this.scheduleSerialReconnect();
    }
  };

  private readonly handleConnect = (): void => {
    if (this.paused || this.disposed) return;
    if (!this.keepAlive) void this.autoConnect();
    else if (!this.port?.readable) this.scheduleSerialReconnect();
  };
}

export function errorText(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}
