# Prototipe Monitoring Lingkungan Berbasis Node Sensor Surya

Implementasi **baru dari nol** untuk prototipe proposal yang diperluas sesuai diagram arsitektur: panel surya 5 V/1 W, BH1750, dua NTC untuk baterai dan panel surya, beberapa ESP32-C3 SuperMini dengan ESP-NOW relay, dan gateway MQTT. Keputusan penggunaan panel/charger/regulator serta pemasangan sensor harus tetap diverifikasi terhadap komponen aktual dan pembimbing.

## Konteks proposal

- **Node sensor:** ESP32-C3 SuperMini, sensor cahaya digital BH1750, dua NTC 10 kΩ untuk suhu baterai dan panel surya, serta pemantauan tegangan baterai dan panel surya.
- **Catu daya yang diusulkan:** panel surya 5 V/1 W, dioda Schottky 1N5819, TP4056, baterai 18650 3,7 V, dan regulator HT7333 3,3 V. Susunan dan kompatibilitasnya perlu diverifikasi sebelum dirakit.
- **Jaringan lokal:** topologi broadcast ESP-NOW dengan image firmware `sensor-relay` (mengukur sekaligus me-relay) dan relay aplikasi terbatas oleh deduplikasi serta TTL/hop.
- **Gateway:** ESP32 menerima paket dan menerbitkan payload JSON ke broker MQTT melalui Wi-Fi.
- **Web:** dashboard statis menerima pesan melalui MQTT over WebSocket dan menampilkan lux, suhu baterai dan panel surya, tegangan baterai dan panel surya, serta daftar node.

Folder ini adalah **prototipe evaluatif**, bukan sistem operasional atau instalasi kampus. Kebutuhan proyek, komponen, rentang pengukuran, lokasi uji, frekuensi sampling, broker, dan kriteria penerimaan perlu disepakati dengan Direktorat UNESA Smart and Sustainability Campus (USSC). Tidak ada asumsi bahwa mitra telah menyetujui proyek atau menyediakan jaringan/fasilitas.

## Struktur

```text
mikrokontroler/
├── platformio.ini
├── partitions.csv
├── include/
│   ├── config.h
│   ├── config.local.example.h
│   └── telemetry.h
├── src/main.cpp
├── web/
│   ├── package.json
│   ├── vite.config.ts
│   ├── tsconfig.json
│   ├── index.html
│   └── src/
└── .github/workflows/pages.yml
```

## Firmware

Dibutuhkan PlatformIO Core. Pilih environment sesuai fungsi board yang diprogram:

Pilih board (`esp32c3` atau `esp32classic`) dan salah satu dari dua image (`gateway` atau `sensor-relay`):

```sh
pio run -e gateway-esp32c3          # gateway + OLED untuk ESP32-C3
pio run -e gateway-esp32classic     # gateway + OLED untuk ESP32 klasik
pio run -e sensor-relay-esp32c3     # sensor + relay untuk ESP32-C3
pio run -e sensor-relay-esp32classic # sensor + relay untuk ESP32 klasik
pio device monitor -b 115200
```

Default `pio run` membangun `gateway-esp32c3`. Gateway menampilkan status koneksi Wi-Fi/SSID, MQTT, jumlah node yang aktif, dan statistik paket pada OLED SSD1306 I2C 128×64 (alamat default `0x3C`). Jika ada lebih dari satu node, layar berganti tiap 5 detik antara status gateway dan halaman tiap node yang berisi lux, suhu, tegangan, RSSI ESP-NOW, hop, nomor urut, serta usia data. Node dianggap aktif bila paket diterima dalam tiga interval sampling. Estimasi jarak tidak ditampilkan karena RSSI saja tidak cukup akurat tanpa kalibrasi lingkungan dan antena. OLED opsional saat runtime: gateway tetap bekerja bila display tidak terdeteksi. Jalur I2C ESP32-C3 adalah SDA GPIO10 / SCL GPIO9; GPIO8 masih dapat dipakai LED onboard/status bila tersedia. ESP32 klasik memakai SDA GPIO21 / SCL GPIO22. Verifikasi pin terhadap revisi board dan wiring aktual. Gateway berkala menyiarkan beacon sinkronisasi, dan node mengadopsi channel serta interval dari gateway.

1. Salin `include/config.local.example.h` menjadi `include/config.local.h`.
2. Wi-Fi dapat dikonfigurasi melalui serial monitor gateway pada 115200 baud. Ketik `help` untuk seluruh perintah atau `help wifi`, `help mesh`, dan `help mqtt` untuk bantuan per kelompok. Gunakan `wifi set <ssid> <password>` untuk WPA2-PSK atau `wifi enterprise <ssid> <username> <password> [identity]` untuk WPA2-Enterprise PEAP/MSCHAPv2. Nilai yang mengandung spasi harus memakai tanda petik ganda, misalnya `wifi set "Rumah Saya" "kata sandi saya"`; tanda petik/backslash literal belum didukung. Kemudian jalankan `wifi save` agar kredensial disimpan di NVS dan `wifi apply` untuk koneksi saat ini. `wifi ca <single-line PEM>` opsional untuk CA kampus; escape baris baru sebagai `\\n`. `wifi clear` hapus profil NVS. Password tidak dicetak ke log. Atau, konfigurasi `WIFI_SSID`, `WIFI_PASSWORD`, dan nilai eduroam di `include/config.local.h` sebelum build. Jangan membagikan serial log saat memasukkan kredensial atau mengunggah firmware personal ke publik.
3. Jika eduroam kampus mensyaratkan verifikasi sertifikat server, minta CA PEM yang benar dari dukungan TI kampus dan konfigurasi melalui `EDUROAM_CA_CERT` atau perintah serial `wifi ca`. Firmware tidak mencetak password ke serial. Mode PEAP dipilih sebagai konfigurasi umum; metode/identitas eduroam dapat berbeda menurut institusi, jadi cocokkan petunjuk IT kampus.
4. Broker gateway default tetap MQTT TCP `test.mosquitto.org:1883`. Untuk MQTT over WebSocket, set dari serial `mqtt transport websocket`, atur TLS dengan `mqtt tls on` (WSS) atau `mqtt tls off` (WS), lalu tentukan endpoint dengan `mqtt set <host> <port> [username] [password]` dan `mqtt path <path>` (default `/mqtt`). Contoh WSS: `mqtt set hint-lab.id 443 ussc <password>`, `mqtt transport websocket`, `mqtt tls on`, `mqtt path /mqtt`. Simpan dengan `mqtt save`. Prefix diubah dengan `mqtt topic <prefix>`. Pengaturan yang sama tersedia di bagian “Konfigurasi broker gateway” GUI web saat serial gateway tersambung. Prefix dipakai untuk topik status gateway dan data telemetri (`<prefix>/gateway/status`, `<prefix>/<last-transmitter-id>/state`); payload JSON `node` menyimpan ID sensor asal, sedangkan topik memakai ID pemancar terakhir (`from`, sensor langsung atau relay terakhir). Nilai build dapat dioverride melalui `include/config.local.h`.
5. Atur mesh dari serial gateway dengan `mesh set <channel> <sensor_interval_ms> <beacon_interval_ms>`, `mesh window <active_window_ms>`, dan `mesh show`. Rentang: channel 1–13, sensor 500–86400000 ms, beacon 100–30000 ms, active window 200–86400000 ms. Sensor interval harus lebih panjang daripada active window; beacon interval maksimum setengah active window. Jadi 500 ms sensor perlu active window <500 ms, sedangkan beacon 30000 ms memerlukan active window >=60000 ms. Set active window dahulu bila ingin menaikkan beacon atau memakai periode sampel singkat. Jika gateway tersambung ke Wi-Fi, channel AP menjadi otoritatif; perintah mesh dengan channel berbeda dari AP ditolak. Konfigurasi disimpan di NVS gateway, dan beacon membawa interval serta channel ke node.
6. Build dan flash gateway terlebih dahulu, lalu build/flash node. Node memindai channel bertahap jika tidak menemukan beacon; ketika tersinkron, mengirim satu sampel pada active window dan deep sleep sampai jadwal berikutnya. Saat console USB terdeteksi, deep sleep ditahan agar konfigurasi/debug tetap dapat dipakai. Serial node C3 diaktifkan hanya saat USB Serial/JTAG mendeteksi host; UART ESP32 klasik tidak dapat membedakan host terhubung, jadi serial tetap aktif.
7. Bagian “Serial monitor” di GUI GitHub Pages mengirim perintah serial umum ke board terhubung melalui Web Serial; perintah `wifi`, `mesh`, dan `mqtt` gateway dikirim melalui jalur ini. Bagian “Mesh ESP-NOW” mengirim `mesh set`/`mesh show`, sedangkan “Konfigurasi broker gateway” menyimpan host, port, kredensial opsional, dan prefix topik MQTT ke NVS gateway. Ketika node terhubung langsung ke serial, perintah yang sama mengatur NVS node. Gateway mengirim beacon sinkronisasi dengan interval lebih pendek daripada interval sampel sensor.

`config.local.h` diabaikan Git agar kredensial tidak ikut terunggah. Default broker MQTT gateway adalah MQTT TCP `test.mosquitto.org:1883` tanpa autentikasi, hanya untuk pengujian publik—jangan kirim data sensitif. Gateway juga mendukung MQTT over WebSocket (WS/WSS) dengan path konfigurabel untuk broker yang hanya mengekspos MQTT lewat WebSocket (misalnya port 443 `/mqtt`). Ubah dari serial (`mqtt set <host> <port> [username] [password]`, `mqtt transport tcp|websocket`, `mqtt tls on|off`, `mqtt path <path>`, `mqtt topic <prefix>`, `mqtt save`) atau bagian konfigurasi broker web GUI. Prefix kustom diterapkan ke pesan status gateway dan topik tiap node, dan disimpan di NVS. MQTT TCP port 1883 tidak terenkripsi; WSS mengenkripsi jalur WebSocket tetapi gateway belum memverifikasi sertifikat broker (koneksi dibuat tanpa CA/fingerprint), jadi WSS tidak melindungi dari broker palsu.

### Catatan eduroam

- Mode Enterprise dipilih eksplisit melalui `wifi enterprise <ssid> <username> <password> [identity]`; untuk build lokal set `WIFI_ENTERPRISE 1` bersama kredensial/SSID. SSID apa pun dapat menggunakan WPA2-Enterprise PEAP/MSCHAPv2; profil NVS lama bernama `eduroam` tetap dimigrasikan sebagai Enterprise.
- ESP32-C3 hanya mendukung Wi-Fi 2,4 GHz. Pastikan lokasi uji menyediakan eduroam 2,4 GHz. Perintah serial untuk profil Wi-Fi menerima field dengan spasi bila dibungkus tanda petik ganda; karakter kontrol, tanda petik literal, dan backslash literal tidak diterima.
- Konfigurasi bawaan memakai PEAP/MSCHAPv2. Institusi yang hanya mengizinkan EAP-TLS (sertifikat klien), WPA3-Enterprise, atau onboarding lewat portal belum didukung oleh kode ini.
- Tanpa `EDUROAM_CA_CERT` atau CA yang disimpan melalui `wifi ca`, verifikasi sertifikat server tidak dikonfigurasi secara eksplisit dan sebagian jaringan dapat menolak atau tidak memberi jaminan identitas server. Isi CA resmi dari IT kampus bila diwajibkan. Jangan menganggap koneksi sudah aman hanya karena berhasil terhubung.
- Banyak jaringan kampus membatasi port masuk/keluar atau menerapkan isolasi klien. Pastikan broker MQTT yang dituju memang dapat dijangkau dari jaringan eduroam; broker lokal di laptop/PC lain sering tidak bisa diakses.
- Gateway mengikuti kanal AP tempat ia terasosiasi. Saat gateway berpindah AP eduroam, kanal dapat berubah dan node ESP-NOW yang memakai `ESPNOW_CHANNEL` tetap tidak akan ikut pindah. Pastikan gateway tetap pada AP/kanal yang sama, atau gunakan AP khusus untuk tautan ESP-NOW. Perubahan kanal hanya dicatat di log, tidak diperbaiki otomatis.
- Kredensial eduroam bersifat personal; konfigurasi ini bukan pengganti kebijakan keamanan atau pendaftaran perangkat yang ditetapkan pihak kampus.

## Sambungan sensor (rancangan awal, cocokkan dengan board dan modul aktual)

Pin sensor-relay ESP32-C3 yang diminta untuk wiring ini: GPIO0 tegangan baterai; GPIO1 tegangan panel surya; GPIO2 NTC baterai; GPIO3 NTC panel surya. GPIO2 adalah pin strapping C3 dan pembagi/NTC yang tersambung di sana dapat memengaruhi boot; verifikasi tegangan strap terhadap skematik board aktual. I2C ESP32-C3: SDA GPIO10 / SCL GPIO9. Untuk ESP32 klasik default firmware memakai GPIO34 tegangan panel; GPIO35 tegangan baterai; GPIO32 NTC baterai; GPIO33 NTC panel; SDA GPIO21 / SCL GPIO22. ESP32 klasik hanya memakai pin **ADC1** (GPIO32–39) karena ADC2 tidak dapat dibaca saat Wi-Fi/ESP-NOW aktif. BH1750 dapat memakai alamat 0x23 (ADDR ke GND) atau 0x5C (ADDR ke VCC); firmware mencoba alamat konfigurasi lalu alamat alternatif dan mengulang deteksi/pembacaan sehingga sensor bisa dilepas-pasang saat berjalan. ESP32 klasik memakai GPIO2 sebagai status LED secara default. LED berkedip saat paket ESP-NOW diterima dan dikirim.

### BH1750

Firmware membaca BH1750 melalui I2C pada mode continuous high-resolution dan menghitung lux sebagai raw / 1.2. Ini implementasi dasar mengikuti skala sensor, bukan kalibrasi sistem. Catat kondisi pemasangan, orientasi, rentang, dan bandingkan dengan alat rujukan bila tersedia.

### Dua NTC 10 kΩ

Firmware membaca NTC baterai dari GPIO2 pada C3 / GPIO32 pada ESP32 klasik dan NTC panel surya dari GPIO3 / GPIO33. Default mengasumsikan pembagi 3V3 → resistor tetap 10 kΩ → titik ADC → NTC 10 kΩ → GND, dengan beta 3950 K dan nominal 25 °C; cocokkan konstanta dan topologi pembagi dengan datasheet NTC yang benar. Tempelkan NTC panel pada bagian belakang panel dengan isolasi listrik yang sesuai. Kedua pembacaan hanya untuk pemantauan, bukan pengganti sensor/proteksi charger atau BMS.

### Tegangan baterai dan panel surya

GPIO0 (baterai) dan GPIO1 (panel) memakai pembagi 10 kΩ / 10 kΩ pada wiring yang disampaikan, sehingga rasio firmware default adalah 2.0. Setiap input harus memakai dua resistor seri dari sumber ke GND dengan titik tengah ke pin ADC; jangan hubungkan panel atau baterai langsung ke ADC. Firmware menolak pembacaan bila tegangan ADC >= `VOLTAGE_ADC_SAFE_MAX_MV` (default 2800 mV), bukan memotong nilai dan menganggapnya valid. Panel tercatat 5 V / 1 W, tetapi angka 5 V nominal tidak menjamin `Voc` aman: ukur tegangan panel tanpa beban pada cahaya kuat. Dengan divider sama, `Voc` 5.6 V akan menghasilkan 2.8 V pada titik ADC dan ditolak; jika `Voc` lebih tinggi, ubah divider agar output ADC selalu dalam rentang aman, kemudian sesuaikan `SOLAR_DIVIDER_RATIO` dan verifikasi hasil terhadap multimeter. Gunakan `SOLAR_MAX_VOLTAGE` untuk batas plausibilitas hasil, bukan sebagai proteksi listrik. GPIO2 adalah pin strap ESP32-C3; cek rangkaian NTC agar level boot tetap benar. Jika tidak memasang pengukuran tegangan, set `FEATURE_BATTERY_SENSE 0`.

**Keselamatan:** Panel 5 V / 1 W tetap dapat menghasilkan open-circuit voltage lebih tinggi dari nilai nominal. Dengan divider 10 kΩ / 10 kΩ, ukur Voc aktual dan pastikan titik tengah tidak melewati batas aman ADC C3; ambang software hanya membuang data yang terlalu tinggi, bukan melindungi pin secara fisik dari tegangan berlebih. Gunakan proteksi hardware yang sesuai bila Voc/rangkaian belum terverifikasi. Jangan merakit/mengukur PHB atau sumber tegangan berbahaya dengan prototipe ini. Gunakan sel 18650 terlindungi, charger Li-ion sesuai kimia dan konfigurasi sel, proteksi arus lebih/overcharge/overdischarge, pembatasan arus, isolasi, penahan sel, dan pengawasan yang sesuai. Verifikasi rancangan catu oleh pembimbing sebelum menghubungkan panel atau baterai. Jangan tinggalkan pengisian tanpa pengawasan.

## Sistem daya surya dan peringatan rancangan

Diagram yang diberikan mengusulkan **panel 5 V/1 W → 1N5819 → TP4056 → sel 18650 → HT7333 3.3 V → ESP32-C3**. Firmware tidak mengendalikan charger/regulator tersebut dan diagram ini masih perlu tinjauan pembimbing sebelum dirakit. TP4056 tetap memerlukan input yang sesuai batas datasheet; panel surya berubah mengikuti irradiance dan open-circuit voltage dapat melampaui rating nominal 5 V. Dioda seri mengurangi tegangan tetapi bukan regulator/power-path. Gunakan charger solar yang sesuai (dengan pembatasan tegangan/arus dan power-path yang tepat), cocokkan dengan spesifikasi sel, serta verifikasi rangkaian oleh pembimbing. Jangan menganggap kombinasi panel–dioda–TP4056 aman atau optimal hanya dari diagram.

HT7333 adalah LDO 3.3 V; headroom, drop-out, arus puncak radio ESP32-C3, arus diam, arus output, dan disipasi perlu diverifikasi. Kapasitas 1 W panel juga belum membuktikan energi cukup; ukur profil beban dan hasil pengisian dalam kondisi nyata. Gunakan sel 18650 terlindungi dan jangan meninggalkan pengisian tanpa pengawasan.

## Alur data / topologi

```text
BH1750 + NTC baterai + NTC panel surya
                  │
                  ▼
  Node sensor ESP32-C3 + ESP-NOW relay broadcast
         ↕ node/relay perantara (ESP32-C3)
                  │
                  ▼
    ESP32 gateway ── Wi-Fi/IP ── MQTT broker
                                      │ MQTT over WebSocket
                                      ▼
                              web/index.html
```

Image `sensor-relay` mengukur sekaligus meneruskan paket untuk mendukung node sensor dan relay perantara; image `gateway` menerima paket dan menerbitkan MQTT. Relay dilakukan dengan rebroadcast, jitter, pengurangan TTL, penambahan hop, dan cache ID+sequence untuk menekan duplikasi/broadcast storm. Ini **protokol relay demonstrasi sederhana, bukan mesh routing yang resilien**; uji topologi, kehilangan paket, interferensi, dan jangkauan diperlukan.

Paket radio telemetri versi 5 membawa ID node sumber, pemancar langsung terakhir (`from`), nomor urut, nomor percobaan kirim, uptime, hop, TTL, flags validitas, lux (centilux), suhu baterai/panel (centi-°C), serta tegangan baterai dan panel (mV). Gateway membalas setiap sampel dengan ACK broadcast yang juga diteruskan relay; node hanya menghapus sampel antrean setelah menerima ACK dengan sequence yang cocok. ACK memastikan gateway menerima frame, bukan bahwa MQTT broker telah menyimpan/menerbitkan datanya. Karena perubahan wire format, semua gateway, sensor, dan relay harus di-flash dengan firmware versi yang sama. Beacon sinkronisasi membawa channel, sensor interval, beacon interval, active window, dan ID gateway asal (`fromId`); relay mengadopsi lalu meneruskan beacon pertama per sequence dengan TTL terbatas, sehingga node yang hanya mendengar relay tetap tahu jadwal berasal dari gateway. Gateway melakukan validasi ukuran/header dan deduplikasi sederhana, lalu menerbitkan:

- `<prefix>/<mac-12-hex-pemancar-terakhir>/state` — JSON telemetri; topik memakai `packet.from` (ID sensor jika diterima langsung, atau ID relay terakhir jika diteruskan), sedangkan field payload `node` tetap mengidentifikasi sensor asal.
- `<prefix>/gateway/status` — retained `online`/`offline`

Prefix default `unesa/ussc/sensor`. Contoh JSON:

```json
{"lx":245.5,"tc":31.2,"ptc":38.7,"bv":3.91,"pv":5.03,"s":3,"h":1,"r":-52,"node":"node-A1B2C3D4E5F6"}
```

ID topik dan `node` menggunakan ID berformat `node-` + 12 digit heksadesimal MAC; `node` menunjukkan sensor sumber, topik menunjukkan pemancar terakhir. Payload membawa pembacaan valid dan sequence/hop/RSSI. Dashboard menampilkan hingga 100 sampel terakhir yang diterima selama halaman terbuka.

**Relay/multi-hop dasar sudah diprogram**, tetapi ini bukan mesh routing otomatis atau protokol yang teruji ketahanan. Firmware menambahkan deduplikasi, jitter acak, hop, dan TTL. Pengiriman broadcast tetap best-effort; topologi, jumlah node, kehilangan paket, duplikasi, interferensi, dan jangkauan harus diuji sebelum menarik kesimpulan.

ESP-NOW broadcast ini tidak dienkripsi. Jangan mengirim data sensitif; penambahan peer terenkripsi dan manajemen kunci dibutuhkan sebelum penggunaan lebih luas. Gateway yang terhubung ke AP menggunakan kanal Wi-Fi AP, jadi semua node dan relay harus diprogram dengan kanal tersebut (lihat log gateway), bukan mengandalkan `ESPNOW_CHANNEL` jika nilainya berbeda. Dashboard web memerlukan broker yang menyediakan MQTT over WebSocket (`ws://` atau, disarankan, `wss://`) dan mengizinkan koneksi browser. Kredensial broker di halaman statis tidak rahasia.

## Upload firmware dan serial monitor di web

Dashboard menyediakan uploader firmware via USB, serial monitor berbasis Web Serial, pengaturan mesh channel/interval, Wi-Fi gateway, dan MQTT TCP/WebSocket gateway melalui serial USB. Gateway juga mendukung OTA melalui GitHub Pages dengan perintah `ota check` dan `ota apply`; tipe image dipilih otomatis berdasarkan chip ESP32-C3 atau ESP32 klasik. OTA hanya untuk gateway, memerlukan Wi-Fi, dan memvalidasi TLS dengan root CA bundle bawaan ESP-IDF (opsional pin CA lewat `OTA_ROOT_CA`), lalu restart setelah update berhasil. Pastikan daya stabil selama update; OTA tidak mengubah firmware sensor/relay. Saat diminta memindai Wi-Fi, gateway menghentikan ESP-NOW sementara, menjalankan scan, lalu menginisialisasikannya kembali pada kanal aktif; jika pemulihan gagal, gateway mencoba ulang tiap 5 detik. Paket atau beacon dapat terlewat selama scan. Untuk GUI MQTT dashboard gunakan URL WebSocket tersendiri; default publik `wss://test.mosquitto.org:8081` harus memakai broker dan prefix topik yang sama dengan gateway (`unesa/ussc/sensor` secara default); port WebSocket dapat diblokir jaringan. Buka situs melalui HTTPS (GitHub Pages) di Chrome/Edge desktop, pilih firmware sesuai board dan kecepatan upload (default 921600 baud, pilihan 115200–921600), sambungkan board dengan kabel USB data, lalu pilih port sekali di bagian Serial monitor dan setujui izin browser. Monitor, konfigurasi, dan uploader memakai port yang sama. Turunkan ke 115200 bila flashing gagal saat menghubungkan. Uploader memeriksa jenis chip sebelum menghapus flash; proses flash menghapus firmware dan data flash lama. Jangan cabut USB saat proses berjalan.

Serial monitor memakai xterm.js pada 115200 baud secara default. Saat halaman dibuka, dashboard memeriksa port USB yang sudah diizinkan lalu menyambung otomatis; auto-reconnect juga mencoba membuka kembali port terpilih jika board sempat lepas. Sesudah upload, monitor mencoba aktif lagi setelah board restart. MQTT.js menyambungkan ulang otomatis, menyambung kembali saat halaman dibuka ulang bila pengaturan broker tersimpan, dan berlangganan kembali ke prefix aktif. Gateway memulai koneksi Wi-Fi di latar belakang agar ESP-NOW tidak tertahan; tiap percobaan dibatasi 20 detik, lalu dicoba ulang dengan backoff 5–60 detik. Modem sleep dinonaktifkan agar MQTT serta ESP-NOW lebih responsif.

Web Serial memerlukan browser yang mendukung API tersebut dan secure context (HTTPS atau localhost); Firefox/Safari belum didukung secara universal. Library frontend seperti esptool-js dan xterm.js dipaketkan oleh Vite dari dependensi npm.

## Web dashboard lokal

Gunakan Node.js 22 seperti di CI. Pasang dependensi dan jalankan server pengembangan Vite dari folder `web`:

```sh
cd web
npm ci
npm run dev
```

Untuk memeriksa build produksi, jalankan `npm run build`, lalu sajikan `web/dist` dengan server statis (misalnya `python3 -m http.server 8000 --directory dist`). `npm test` menjalankan tes unit Vitest, sedangkan `npm run typecheck` memeriksa tipe TypeScript. Build memakai base relatif agar dapat diterbitkan di subpath GitHub Pages. Isi URL WebSocket broker dan prefix topik, lalu hubungkan. Preferensinya disimpan lokal pada browser. Web dashboard tidak menyediakan backend, autentikasi, penyimpanan historis, atau broker; semua itu memerlukan infrastruktur terpisah.

## Publikasi GitHub Pages

Workflow `.github/workflows/pages.yml` menjalankan `npm ci`, `npm test`, dan `npm run build` dalam job web terpisah dari build firmware. Sebelum deploy, workflow menggabungkan hasil build web dengan `commit.json` di root situs dan paket untuk keempat target (gateway dan sensor-relay untuk ESP32-C3 serta ESP32 klasik). Biner dan manifest tiap target tetap berada di `firmware/<target>/`, dan manifest kompatibilitas tetap di `firmware/manifest.json`. Build web lokal tidak menghasilkan file firmware tersebut.

Aktifkan Pages dengan sumber **GitHub Actions**. Situs statis tetap perlu broker MQTT WebSocket yang dapat dijangkau browser.

## Batasan dan rencana uji

- Dukungan pembacaan yang diprogram: BH1750 I2C, dua NTC (baterai dan panel surya), dan divider tegangan baterai serta panel surya.
- NTC diasumsikan beta 3950 K; cocokkan dengan datasheet aktual.
- Kedua NTC memakai asumsi beta 3950 K dan pembagi tetap 10 kΩ; cocokkan dengan datasheet serta konfigurasi rangkaian aktual.
- Baterai dan charger solar memerlukan tinjauan listrik/termal terpisah; jangan gunakan susunan TP4056 pada panel surya tanpa memastikan batas input dan kebutuhan charger solar.
- Estimasi ketahanan baterai belum dapat dinyatakan sebelum arus sistem, siklus sampling, panel, kapasitas sel, dan kondisi pencahayaan diuji.
- Deep sleep diaktifkan secara default pada image sensor-relay C3 dan klasik; perangkat hanya mendengarkan/merelay selama active window terjadwal, lalu tidur. Relay tidak dapat meneruskan paket selama tidur; sebelum deep sleep antrean relay yang tersedia di-flush, tetapi tetap tidak ada jaminan radio saat antrean terlalu lama. UART ESP32 klasik tidak dapat mendeteksi host serial untuk menahan sleep. Sensor mengirim batch sampel tertunda di active window dan menyimpannya di RTC RAM sampai ACK gateway diterima (maksimal 16 sampel; hilang saat daya benar-benar terputus atau jika antrean penuh). Retry mengirim sequence yang sama dengan nomor attempt baru. Untuk relay yang harus selalu mendengarkan, nonaktifkan `NODE_DEEP_SLEEP` saat build dan uji konsumsi dayanya.
- Gateway queue bersifat RAM/best-effort; pesan dapat hilang jika broker putus atau queue penuh. Mekanisme ini belum memiliki store-and-forward.
- Relay sederhana tidak menjamin pengiriman, routing optimal, atau pemulihan rute; TTL dan deduplikasi hanya batas dasar.
- Target kinerja numerik ditetapkan setelah komponen, lingkungan, jumlah node, dan metode uji disepakati.
- Belum ada klaim uji perangkat keras atau penerapan lapangan.

Rencana uji: pembacaan BH1750 dibanding alat rujukan, verifikasi pembagi dan pembacaan dua NTC, uji node langsung dan relay dengan hitung paket hilang/duplikat serta keberhasilan ACK, publish MQTT, pengukuran arus dan energi catu, tinjauan keselamatan, dokumentasi, dan validasi pembimbing/mitra.
