export {};

// Minimal local Web Serial types: @types/w3c-web-serial is not a project dependency.
declare global {
  interface SerialPortInfo {
    usbVendorId?: number;
    usbProductId?: number;
  }

  interface SerialPort {
    readonly readable: ReadableStream<Uint8Array> | null;
    readonly writable: WritableStream<Uint8Array> | null;
    getInfo(): SerialPortInfo;
    open(options: { baudRate: number; dataBits?: number; stopBits?: number; parity?: string; bufferSize?: number; flowControl?: string }): Promise<void>;
    close(): Promise<void>;
  }

  interface SerialPortRequestOptions {
    filters?: { usbVendorId?: number; usbProductId?: number }[];
  }

  interface Serial extends EventTarget {
    getPorts(): Promise<SerialPort[]>;
    requestPort(options?: SerialPortRequestOptions): Promise<SerialPort>;
    onconnect: ((event: Event) => void) | null;
    ondisconnect: ((event: Event & { port?: SerialPort }) => void) | null;
  }

  interface Navigator {
    readonly serial: Serial;
  }
}
