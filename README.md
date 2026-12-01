# IoT Gallon Sensor

Pemantau galon berbasis ESP32. Perangkat membaca sensor level, mengirim status ke server Node.js, dan menampilkan dashboard secara langsung. Saat galon kosong, server mengirim peringatan ke Telegram.

## Isi repositori

| Folder | Fungsi |
| --- | --- |
| `esp_gallon_sensor/` | Firmware ESP32 dan halaman konfigurasi (SPIFFS) |
| `server_gallon_sensor/` | API, dashboard, dan notifikasi Telegram |

## Cara kerja

1. Sensor digital di GPIO 18 memakai pull-up internal. `LOW` berarti galon kosong, `HIGH` berarti terisi. Perubahan status didebounce 500 ms.
2. ESP32 mengirim `POST` JSON ke server, dengan header `X-API-KEY`.
3. Server mencocokkan `device_id` dan kunci di `server_gallon_sensor/registry.json`.
4. Galon kosong memperbarui dashboard dan mengirim pesan Telegram. Galon terisi hanya memperbarui dashboard. Heartbeat menandai perangkat tetap online.
5. Dashboard menerima pembaruan lewat Socket.IO. Perangkat dianggap offline jika tidak ada pembaruan selama 3 menit.

```text
Sensor GPIO 18 --> ESP32 --> POST /api/... --> Node.js --> Dashboard
                                              \-> Telegram (hanya saat kosong)
```

## Perangkat

- Board ESP32 (Arduino core ESP32)
- Sensor kontak digital pada GPIO 18 (aktif `LOW` = kosong)
- Jaringan Wi-Fi untuk ESP32 dan komputer yang menjalankan server
- Bot Telegram, jika notifikasi dipakai

`DEVICE_ID` tertulis langsung di firmware. Sketsa bawaan memakai `GLN001`.

## Menjalankan server

Butuh Node.js.

```bash
cd server_gallon_sensor
npm install
node app.js
```

Dashboard terbuka di `http://localhost:3000`. Server mendengarkan di `0.0.0.0`, jadi perangkat lain di jaringan yang sama bisa mengaksesnya lewat IP komputer ini.

Sebelum menjalankan, sesuaikan dua hal:

1. Daftarkan perangkat di `registry.json`. Kunci harus sama dengan API key yang diisi di halaman ESP32.

```json
{
  "GLN001": "ganti-dengan-kunci-unik"
}
```

2. Isi token bot dan chat id Telegram di bagian atas `server_gallon_sensor/app.js` (`TELE_TOKEN` dan `TELE_CHAT_ID`). Token yang sudah ada di repositori ini sebaiknya diganti, karena repositori bersifat publik.

## Mengunggah firmware

Library yang diperlukan di Arduino IDE:

- Inti ESP32 (menyediakan `WiFi`, `WebServer`, `HTTPClient`, `SPIFFS`)
- [ArduinoJson](https://arduinojson.org/)

Langkah:

1. Buka `esp_gallon_sensor/esp_gallon_sensor.ino`.
2. Pilih board ESP32 dan port yang benar.
3. Jika perangkat bukan `GLN001`, ubah `DEVICE_ID`, `AP_SSID`, dan `AP_PASSWORD`.
4. Unggah isi folder `esp_gallon_sensor/data/` ke SPIFFS (Sketch Data Upload / Upload Filesystem Image). Folder itu berisi halaman login dan konfigurasi.
5. Unggah sketsa. Serial monitor memakai 115200 baud.

## Mengatur perangkat

Setelah boot, ESP32 membuat access point sekaligus mencoba Wi-Fi yang tersimpan.

| Item | Nilai bawaan |
| --- | --- |
| SSID access point | `GLN001` |
| Kata sandi access point | `12345678` |
| Alamat halaman setup | `http://192.168.4.1` |
| Kata sandi admin halaman setup | `Password1` |
| Interval heartbeat | 60 detik |

1. Sambungkan ponsel atau laptop ke access point perangkat.
2. Buka `http://192.168.4.1`, masuk dengan kata sandi admin.
3. Pindai Wi-Fi, isi sandi jaringan, lalu isi alamat server lengkap dengan skema, misalnya `http://192.168.1.20:3000`.
4. Isi API key yang sama dengan entri perangkat di `registry.json`.
5. Isi path API seperti tabel di bawah, lalu simpan. Perangkat akan restart.

| Fungsi | Path yang harus diisi |
| --- | --- |
| Galon kosong | `/api/galon/kosong` |
| Galon terisi | `/api/galon/ganti` |
| Heartbeat | `/api/breathing` |

Path galon terisi di server adalah `/api/galon/ganti`. Nilai awal di firmware adalah `/api/galon/isi`, jadi path itu harus diganti di halaman setup. Kalau tidak, status terisi tidak masuk ke dashboard.

Konfigurasi tersimpan di SPIFFS sebagai `/config.json`.

## API

Setiap permintaan memakai `Content-Type: application/json` dan header `X-API-KEY`. Kunci yang tidak cocok dengan `device_id` di `registry.json` ditolak dengan HTTP 401.

```json
{
  "device_id": "GLN001",
  "status": "EMPTY",
  "ip": "192.168.1.50",
  "esp_time": "2026-12-01 17:00:00"
}
```

`esp_time` memakai zona WIB (GMT+7) dari NTP `id.pool.ntp.org`. Field ini boleh tidak ada.

| Method | Path | Efek |
| --- | --- | --- |
| `POST` | `/api/galon/kosong` | Status `EMPTY`, lalu kirim Telegram |
| `POST` | `/api/galon/ganti` | Status `FILLED` |
| `POST` | `/api/breathing` | Perbarui waktu terakhir terlihat dan tandai `ONLINE` |

Nilai `status` yang dikirim firmware: `EMPTY`, `FILLED`, dan `ALIVE`.

## Dashboard

Halaman utama menampilkan kartu tiap perangkat: status air, koneksi online/offline, alamat IP, dan waktu sinkron terakhir. Jumlah perangkat online ada di panel atas. Peramban bisa menampilkan notifikasi saat galon menjadi kosong atau perangkat terputus.

## Menambah perangkat

1. Duplikasi sketsa, lalu ganti `DEVICE_ID`, `AP_SSID`, dan `AP_PASSWORD`.
2. Tambahkan pasangan `device_id` dan kunci di `registry.json`, kemudian jalankan ulang server.
3. Unggah firmware dan filesystem, lalu isi API key serta path yang sama di halaman setup perangkat itu.
