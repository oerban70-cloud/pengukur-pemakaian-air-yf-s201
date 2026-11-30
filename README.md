# Pengukur Pemakaian Air Rumah — ESP32 + YF-S201 + LCD I2C

Tagihan air membengkak, tapi kamu tidak tahu ke mana airnya pergi? Alat kecil
ini mencatat setiap liter air yang lewat di pipamu: debitnya (liter/menit)
dan total pemakaiannya (liter) tampil langsung di LCD.

Turbin di dalam sensor aliran YF-S201 berputar saat air mengalir; tiap
putaran menghasilkan pulsa yang dihitung ESP32 lewat interrupt. LED hijau
menyala selama air mengalir, dan tombol reset mengembalikan total liter ke nol.

Video penjelasan (60 detik):
https://www.youtube.com/shorts/FxjzfRnfRuM

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32 DevKit | Otak alat |
| Sensor aliran YF-S201 | Turbin + Hall, ulir G1/2, 1–30 liter/menit |
| LCD 16x2 I2C (0x27) | Tampil debit + total liter |
| Resistor 10k + 20k | Pembagi tegangan pulsa 5V ke sekitar 3,3V |
| LED hijau | Menyala saat air mengalir (seri 220 Ω ke GND) |
| Tombol | Reset total liter (INPUT_PULLUP) |

## Wiring

| Dari | Ke |
|---|---|
| YF-S201 VCC (merah) | 5V (VIN) |
| YF-S201 GND (hitam) | GND |
| YF-S201 DATA (kuning) | Pembagi 10k + 20k ke GPIO34 (interrupt) |
| LCD SDA / SCL | GPIO21 / GPIO22 |
| LCD VCC | 5V (VIN) |
| LED hijau | GPIO32 (seri 220 Ω ke GND) |
| Tombol reset | GPIO14 ke GND |
| Semua GND | Digabung |

Skema lengkap: [schematic.png](schematic.png)

## Perhatian tegangan

YF-S201 dicatu 5V, jadi pulsa DATA naik sampai sekitar 5V — lebih dari batas
3,3V pin GPIO ESP32. Karena itu sinyal DATA dilewatkan pembagi tegangan
10k + 20k (sekitar 3,3V) sebelum masuk GPIO34. Jangan sambung DATA langsung
ke ESP32.

## Cara kerja

1. Air mengalir memutar turbin YF-S201; sensor Hall mengirim pulsa digital.
2. ESP32 menghitung pulsa lewat interrupt (tiap pulsa = satu kejadian).
3. Tiap detik, debit dihitung dari pulsa yang masuk selama satu detik:
   debit (liter/menit) = pulsa per detik x 60 / 450.
4. Total liter = jumlah semua pulsa / 450, terus bertambah selama air mengalir.
5. LCD baris 1 menampilkan debit, baris 2 menampilkan total liter.
6. LED hijau menyala selama debit lebih dari 0.
7. Tekan tombol reset untuk mengembalikan total liter ke nol.

## Kalibrasi

Datasheet YF-S201: frekuensi pulsa F (Hz) = 7,5 x Q (liter/menit), jadi
1 liter = 7,5 x 60 = 450 pulsa. Nilai ini nominal dan akurasi sensor sekitar
±10% tanpa kalibrasi. Untuk hasil lebih akurat, alirkan volume yang diketahui
(mis. jerigen 5 liter), lalu ubah `PULSA_PER_LITER` di sketch menjadi
pulsa terhitung / liter terukur.

## Konfigurasi (di awal sketch)

- `PIN_FLOW_SINYAL` (34) — pin interrupt untuk DATA YF-S201.
- `PIN_LED_HIJAU` (32) — LED hijau, aktif HIGH.
- `PIN_TOMBOL_RESET` (14) — tombol reset total, aktif LOW.
- `PULSA_PER_LITER` (450.0) — kalibrasi datasheet; ubah setelah kalibrasi.
- `DEBIT_MINIMAL` (0,05) — di bawah ini dianggap tidak ada aliran.
- `INTERVAL_UKUR_MS` (1000) — hitung dan tampil tiap 1 detik.

## Library yang dibutuhkan

| Library | Versi | Keterangan |
|---|---|---|
| LiquidCrystal_I2C | 1.1.2 | LCD 16x2 I2C |

Library di atas juga tersedia sebagai ZIP di folder [`libraries/`](libraries/)
— install lewat Arduino IDE: Sketch → Include Library → Add .ZIP Library.

## Compile

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 PengukurPemakaianAir
```

Terverifikasi 30 Nov 2026: sketch 318.953 byte (24% flash),
RAM 25.128 byte (7%), ESP32 core 4.0.0.

## Lisensi

MIT — lihat [LICENSE](LICENSE).
