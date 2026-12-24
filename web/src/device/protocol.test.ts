import { describe, expect, it } from 'vitest';
import {
  FIRMWARE_TARGETS,
  firmwareChipFamily,
  firmwareChipMatches,
  firmwareTargetForSelection,
  meshStatusForLine,
  parseFirmwareManifest,
  parseMeshConfig,
  parseWifiScanLine,
  resolveFirmwarePartUrl,
  splitSerialLines,
  validFlashBaud,
  wifiScanAuth,
} from './protocol';

describe('firmware chip detection', () => {
  it('detects only supported chip families from esptool names', () => {
    expect(firmwareChipFamily('ESP32-C3 (QFN32) (revision v0.4)')).toBe('ESP32-C3');
    expect(firmwareChipFamily('ESP32-D0WDQ6 (revision 1)')).toBe('ESP32');
    expect(firmwareChipFamily('ESP32-S3 (QFN56) (revision v0.2)')).toBeNull();
    expect(firmwareChipFamily('unknown')).toBeNull();
  });
});

describe('firmware target selection', () => {
  it('selects the chosen role for the detected chip family', () => {
    expect(firmwareTargetForSelection('gateway', 'ESP32-C3')?.id).toBe('gateway-esp32c3');
    expect(firmwareTargetForSelection('sensor-relay', 'ESP32')?.id).toBe('sensor-relay-esp32classic');
  });

  it('returns null until a supported chip is detected', () => {
    expect(firmwareTargetForSelection('gateway', null)).toBeNull();
  });
});

describe('firmware chip guard', () => {
  it('rejects a classic ESP32 firmware when a C3 is detected', () => {
    expect(firmwareChipMatches('ESP32-C3 (QFN32) (revision v0.4)', 'ESP32')).toBe(false);
    expect(firmwareChipMatches('ESP32-C3 (QFN32) (revision v0.4)', 'ESP32-C3')).toBe(true);
  });

  it('rejects a C3 firmware when a classic ESP32 is detected', () => {
    expect(firmwareChipMatches('ESP32-D0WDQ6 (revision 1)', 'ESP32-C3')).toBe(false);
    expect(firmwareChipMatches('ESP32-D0WDQ6 (revision 1)', 'ESP32')).toBe(true);
    expect(firmwareChipMatches('ESP32-D0WDQ6-V3 (revision 3)', 'ESP32')).toBe(true);
    expect(firmwareChipMatches('ESP32-U4WDH (revision 1)', 'ESP32')).toBe(true);
  });

  it('does not accept other ESP32 families as classic ESP32', () => {
    expect(firmwareChipMatches('ESP32-S3 (QFN56) (revision v0.2)', 'ESP32')).toBe(false);
    expect(firmwareChipMatches('ESP32-C6 (QFN40) (revision v0.0)', 'ESP32')).toBe(false);
    expect(firmwareChipMatches('Unknown ESP32', 'ESP32')).toBe(false);
  });
});

describe('firmware manifest', () => {
  const target = FIRMWARE_TARGETS[0];

  it('accepts a matching three-part manifest', () => {
    const manifest = {
      builds: [
        {
          chipFamily: 'ESP32-C3',
          parts: [
            { path: 'bootloader.bin', offset: 0 },
            { path: 'partitions.bin', offset: 32768 },
            { path: 'firmware.bin', offset: 65536 },
          ],
        },
      ],
    };
    expect(parseFirmwareManifest(manifest, target)).toEqual({
      ok: true,
      parts: manifest.builds[0].parts,
    });
  });

  it('rejects wrong chip and non-integer offsets', () => {
    expect(parseFirmwareManifest({ builds: [{ chipFamily: 'ESP32', parts: [] }] }, target).ok).toBe(false);
    expect(
      parseFirmwareManifest(
        {
          builds: [
            {
              chipFamily: 'ESP32-C3',
              parts: [
                { path: 'a', offset: 0 },
                { path: 'b', offset: 1 },
                { path: 'c', offset: 1.5 },
              ],
            },
          ],
        },
        target,
      ).ok,
    ).toBe(false);
  });

  it('restricts part URLs to the page origin', () => {
    const base = new URL('https://example.test/firmware/gateway-esp32c3/');
    expect(resolveFirmwarePartUrl(base, 'firmware.bin', 'https://example.test')).toBe(
      'https://example.test/firmware/gateway-esp32c3/firmware.bin',
    );
    expect(resolveFirmwarePartUrl(base, 'https://evil.test/firmware.bin', 'https://example.test')).toBeNull();
    expect(resolveFirmwarePartUrl(base, '/other/firmware.bin', 'https://example.test')).toBe(
      'https://example.test/other/firmware.bin',
    );
  });

  it('rejects out-of-range baud rates', () => {
    expect(validFlashBaud(460800)).toBe(true);
    expect(validFlashBaud(1200)).toBe(false);
    expect(validFlashBaud(3000000)).toBe(false);
  });
});

describe('serial line splitting', () => {
  it('emits complete lines and keeps partial data as pending', () => {
    expect(splitSerialLines('', 'one\r\ntwo\npart')).toEqual({ lines: ['one', 'two'], pending: 'part' });
    expect(splitSerialLines('part', 'ial\n')).toEqual({ lines: ['partial'], pending: '' });
  });
});

describe('Wi-Fi scan parsing', () => {
  it('parses valid JSON lines and ignores malformed ones', () => {
    const network = parseWifiScanLine('WIFI_SCAN_JSON:{"ssid":"Lab","rssi":-52,"channel":6,"auth":"WPA2 PSK","secure":true}');
    expect(network).toEqual({ ssid: 'Lab', rssi: -52, channel: 6, auth: 'WPA2 PSK', secure: true });
    expect(network && wifiScanAuth(network)).toBe('psk');
    expect(parseWifiScanLine('WIFI_SCAN_JSON:{bad')).toBeNull();
    expect(parseWifiScanLine('WIFI_SCAN_JSON:{"ssid":"x","rssi":"-52","channel":6}')).toBeNull();
    expect(parseWifiScanLine('WIFI_SCAN_BEGIN')).toBeNull();
  });

  it('detects enterprise auth case-insensitively', () => {
    expect(wifiScanAuth({ ssid: 'eduroam', rssi: -60, channel: 1, auth: 'WPA2 Enterprise' })).toBe('enterprise');
    expect(wifiScanAuth({ ssid: 'open', rssi: -60, channel: 1 })).toBeNull();
  });
});

describe('mesh responses', () => {
  it('parses the gateway configuration response', () => {
    expect(parseMeshConfig('[mesh] channel=6 sensor_interval_ms=300000 beacon_interval_ms=1000 active_window_ms=3000')).toEqual({
      channel: '6',
      sensorMs: '300000',
      beaconMs: '1000',
      windowMs: '3000',
    });
    expect(parseMeshConfig('[mesh] channel=6')).toBeNull();
  });

  it('classifies saved and error lines', () => {
    expect(meshStatusForLine('[mesh] saved in NVS; reboot to apply local configuration')).toEqual({
      text: '[mesh] saved in NVS; reboot to apply local configuration; reboot gateway dan nodes untuk menerapkan.',
      error: false,
    });
    expect(meshStatusForLine('[mesh] usage: mesh window <active_window_ms 200..86400000>')?.error).toBe(true);
    expect(meshStatusForLine('[wifi] something')).toBeNull();
  });
});
