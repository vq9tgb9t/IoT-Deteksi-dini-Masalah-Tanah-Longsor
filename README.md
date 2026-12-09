# Firmware ESP32 Prototipe Deteksi Longsor

Firmware ini membaca sensor tanah YL-69, pelat hujan MH-RD, dan giroskop MPU6050. ESP32 menentukan status simulasi maket, mengendalikan buzzer, serta dapat mengirim telemetri ke dasbor melalui MQTT.

## Isi repositori

| Lokasi | Isi |
| --- | --- |
| [GyroscopeTest](GyroscopeTest/) | Sketch Arduino, koneksi MQTT, dan tabel model tanah untuk ESP32. |
| [model_soil.joblib](models/model_soil.joblib) | Model Random Forest yang menghasilkan kategori tanah kering, lembap, dan basah. |
| [model_status_pilot.joblib](models/model_status_pilot.joblib) | Model percobaan untuk memprediksi Aman, Waspada, dan Bahaya. |
| [evaluasi-status-pilot.txt](models/evaluasi-status-pilot.txt) | Hasil evaluasi model status pada rekaman maket. |

## Sambungan

| Perangkat | Sambungan ESP32 |
| --- | --- |
| YL-69 | AO ke GPIO34 |
| MH-RD | AO ke GPIO35 |
| MPU6050 | SDA ke GPIO21, SCL ke GPIO22 |
| Buzzer | Sinyal GPIO13, GND bersama. Gunakan penggerak sesuai tipe dan arus buzzer. |

Hubungkan ketiga modul sensor ke 3,3 V dan GND bersama.

## Unggah lewat Arduino IDE 2

1. Unduh source repositori dan ekstrak. Buka `GyroscopeTest/GyroscopeTest.ino` di **Arduino IDE 2**. Pertahankan nama folder `GyroscopeTest`.
2. Pasang paket board **esp32 by Espressif Systems** versi **4.0.0** dari Boards Manager. Pilih **ESP32 Dev Module** untuk ESP32 klasik. Di **Tools → Partition Scheme**, pilih **Huge APP (3MB No OTA/1MB SPIFFS)**. Sketch memakai pustaka bawaan paket board.
3. Untuk membaca sensor di USB dan menjalankan buzzer lokal, lanjutkan langsung ke upload. Untuk mengirim data ke dasbor, lihat konfigurasi jaringan di bawah.
4. Sambungkan board, pilih port serial, lalu klik **Upload**. Buka **Serial Monitor 115200 baud**. Diamkan MPU6050 saat ESP32 menyala agar kalibrasi awal berhasil. Cari baris ADC tanah, ADC pelat, puncak gyro, dan status.

[Panduan pemasangan paket ESP32 dari Espressif](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)

## Sambungkan ke dasbor

Salin `GyroscopeTest/NetworkSecrets.example.h` menjadi `GyroscopeTest/NetworkSecrets.h`. Isi nama dan kata sandi Wi-Fi 2,4 GHz, alamat broker **MQTT lewat WebSocket aman (WSS)**, serta akun MQTT yang diberikan pengelola. Endpoint proyek adalah `wss://iot-longsor.projectar.web.id:443/mqtt`. Firmware menerbitkan telemetri ke `uas/maket/telemetry`. Setelah mengubah konfigurasi, upload ulang firmware. Simpan file konfigurasi lokal. Git mengabaikan `NetworkSecrets.h`.

Serial Monitor menampilkan **MQTT: EMQX terhubung** ketika koneksi berhasil. Status dari perangkat proyek tampil di [dasbor warga](https://iot-longsor.projectar.web.id/page/warga). Speaker Bluetooth bersifat opsional dan dinonaktifkan pada konfigurasi contoh.

## Cara ESP32 memakai model

ESP32 memakai [SoilModel.h](GyroscopeTest/SoilModel.h), tabel prediksi dari `model_soil.joblib` untuk indeks kelembapan 0–100. Hasil kategori tanah digabung dengan pelat hujan dan giroskop melalui aturan firmware. Ambang bawaan gyro adalah 2,0 °/s untuk Waspada dan 10,0 °/s untuk Bahaya. Bahaya bertahan sekitar lima detik setelah puncak gerakan terakhir.

File `.joblib` dibuka di Python untuk analisis atau pengujian. Model status tiga sensor masih merupakan model pilot. Alarm ESP32 memakai aturan ambang dan tabel kelembapan. Semua status pada proyek ini adalah simulasi maket.
