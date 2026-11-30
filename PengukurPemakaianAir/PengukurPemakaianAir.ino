// PengukurPemakaianAir — Pengukur pemakaian air rumah (ESP32 + YF-S201 + LCD I2C)
// ---------------------------------------------------------------------------
// Sensor aliran YF-S201 dipasang seri di pipa air rumah (ulir G1/2).
// Turbin di dalamnya berputar saat air mengalir; sensor Hall mengubah tiap
// putaran menjadi pulsa digital. ESP32 menghitung pulsa lewat interrupt,
// lalu mengubahnya menjadi debit (liter/menit) dan total pemakaian (liter)
// yang ditampilkan di LCD 16x2 I2C tiap detik.
//
// Kalibrasi (datasheet YF-S201, terverifikasi):
//   Frekuensi pulsa  F (Hz) = 7,5 x Q (liter/menit)
//   jadi 1 liter = 7,5 x 60 = 450 pulsa  (PULSA_PER_LITER = 450)
//   Rentang ukur 1-30 liter/menit, akurasi sekitar +-10% tanpa kalibrasi.
//   Kalibrasi sendiri: alirkan volume yang diketahui (mis. jerigen 5 liter),
//   lalu ubah PULSA_PER_LITER = pulsa terhitung / liter terukur.
//
// PERHATIAN TEGANGAN: YF-S201 dicatu 5 V, jadi pulsa keluarannya naik
// sampai sekitar 5 V — LEBIH dari batas 3,3 V pin GPIO ESP32. Karena itu
// sinyal DATA dilewatkan pembagi tegangan 10k + 20k (sekitar 3,3 V)
// sebelum masuk GPIO34. JANGAN sambung DATA langsung ke ESP32.
//
// LED hijau menyala selama air mengalir (debit lebih dari 0).
// Tombol reset: tekan untuk mengembalikan total liter ke nol.
//
// Wiring (lihat schematic.png):
//   YF-S201  merah (VCC)  -> 5V (VIN), hitam (GND) -> GND
//   YF-S201  kuning (DATA) -> pembagi 10k + 20k -> GPIO34 (interrupt)
//   LCD 16x2 I2C (0x27) SDA -> GPIO21, SCL -> GPIO22, VCC -> 5V, GND -> GND
//   LED hijau (seri resistor 220 ohm)  anoda -> GPIO32, katoda -> GND
//   Tombol reset  kaki 1 -> GPIO14, kaki 2 -> GND (INPUT_PULLUP, aktif LOW)
//   ESP32 dicatu USB 5V.
//
// Library yang dipakai:
//   LiquidCrystal_I2C 1.1.2 (lihat folder libraries/)
// ---------------------------------------------------------------------------

#include <LiquidCrystal_I2C.h>
#include <Wire.h>

// ------------------------- Konfigurasi -------------------------------------
// Pin sensor dan aktuator.
constexpr uint8_t PIN_FLOW_SINYAL = 34;  // DATA YF-S201 via pembagi tegangan
constexpr uint8_t PIN_LED_HIJAU   = 32;  // LED hijau, aktif HIGH
constexpr uint8_t PIN_TOMBOL_RESET = 14; // tombol reset total, aktif LOW

// Pin I2C LCD (pin default Wire ESP32).
constexpr uint8_t PIN_LCD_SDA = 21;
constexpr uint8_t PIN_LCD_SCL = 22;

// Alamat dan ukuran LCD.
constexpr uint8_t LCD_ALAMAT = 0x27;
constexpr uint8_t LCD_KOLOM  = 16;
constexpr uint8_t LCD_BARIS  = 2;

// Kalibrasi YF-S201 (datasheet: F = 7,5 x Q, jadi 450 pulsa per liter).
constexpr float PULSA_PER_LITER = 450.0f;

// Ambang debit: di bawah ini dianggap tidak ada aliran (turbin diam).
constexpr float DEBIT_MINIMAL = 0.05f;  // liter/menit

// Sampling dan interval ukur.
constexpr uint32_t INTERVAL_UKUR_MS = 1000;  // hitung + tampil tiap 1 detik
constexpr uint32_t DEBOUNCE_TOMBOL_MS = 300;  // anti-bouncing tombol reset
constexpr uint32_t TAMPIL_RESET_MS = 1500;    // lama pesan "Total direset"
constexpr uint32_t BAUD_SERIAL = 115200;

// ------------------------- Objek global ------------------------------------
LiquidCrystal_I2C lcd(LCD_ALAMAT, LCD_KOLOM, LCD_BARIS);

// Penghitung pulsa; volatile karena diubah di dalam interrupt.
volatile uint32_t jumlahPulsa = 0;

float totalLiter = 0.0f;       // total pemakaian sejak nyala / reset
uint32_t pulsaTerakhir = 0;    // pulsa pada pengukuran sebelumnya
uint32_t waktuUkurTerakhir = 0;  // millis() pengukuran terakhir
uint32_t waktuTombolTerakhir = 0;  // millis() tekan tombol terakhir
uint32_t waktuResetTampil = 0;     // millis() saat pesan reset ditampilkan
bool sedangTampilReset = false;    // sedang menampilkan "Total direset"

// ------------------------- Fungsi ------------------------------------------
// Interrupt: tiap pulsa dari YF-S201 menambah penghitung satu.
// Harus sependek mungkin — tanpa Serial, tanpa delay, tanpa akses LCD.
void IRAM_ATTR hitungPulsa() {
  jumlahPulsa++;
}

// Hitung debit (liter/menit) dari pulsa yang masuk selama satu jendela ukur:
// debit = (pulsa / detik jendela) x 60 / PULSA_PER_LITER.
float pulsaKeDebit(uint32_t pulsaJendela, float detikJendela) {
  if (detikJendela <= 0.0f) {
    return 0.0f;
  }
  return (pulsaJendela / detikJendela) * 60.0f / PULSA_PER_LITER;
}

// Tampilkan debit dan total di LCD (baris 1 debit, baris 2 total liter).
void tampilkanLcd(float debit, float total) {
  lcd.setCursor(0, 0);
  lcd.print("Debit ");
  lcd.print(debit, 2);
  lcd.print(" L/mnt");
  lcd.setCursor(0, 1);
  lcd.print("Total ");
  lcd.print(total, 2);
  lcd.print(" L   ");
}

// Tampilkan pesan singkat saat total baru direset.
void tampilkanPesanReset() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Total direset");
  lcd.setCursor(0, 1);
  lcd.print("Mulai dari 0 L");
}

// Cek tombol reset (aktif LOW, debounce 300 ms). Mengembalikan true bila
// tombol ditekan dan diterima — pemanggil lalu mengosongkan total.
bool tombolResetDitekan(uint32_t sekarang) {
  if (digitalRead(PIN_TOMBOL_RESET) != LOW) {
    return false;
  }
  if (sekarang - waktuTombolTerakhir < DEBOUNCE_TOMBOL_MS) {
    return false;
  }
  waktuTombolTerakhir = sekarang;
  return true;
}

void setup() {
  Serial.begin(BAUD_SERIAL);
  Serial.println("Pengukur pemakaian air mulai...");

  pinMode(PIN_FLOW_SINYAL, INPUT);
  pinMode(PIN_LED_HIJAU, OUTPUT);
  pinMode(PIN_TOMBOL_RESET, INPUT_PULLUP);
  digitalWrite(PIN_LED_HIJAU, LOW);

  // Interrupt di tepi naik: tiap pulsa YF-S201 memanggil hitungPulsa().
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_SINYAL), hitungPulsa, RISING);

  Wire.begin(PIN_LCD_SDA, PIN_LCD_SCL);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Pengukur Air");
  lcd.setCursor(0, 1);
  lcd.print("ESP32 + YF-S201");
  delay(2000);
  lcd.clear();

  waktuUkurTerakhir = millis();
}

void loop() {
  uint32_t sekarang = millis();

  // Tombol reset: kosongkan total dan tampilkan pesan sebentar.
  if (tombolResetDitekan(sekarang)) {
    noInterrupts();
    jumlahPulsa = 0;
    interrupts();
    pulsaTerakhir = 0;
    totalLiter = 0.0f;
    tampilkanPesanReset();
    sedangTampilReset = true;
    waktuResetTampil = sekarang;
    Serial.println("Total direset ke 0 L");
  }

  // Pesan reset ditampilkan 1,5 detik, lalu kembali ke tampilan ukur.
  if (sedangTampilReset && sekarang - waktuResetTampil >= TAMPIL_RESET_MS) {
    sedangTampilReset = false;
    lcd.clear();
  }

  if (sekarang - waktuUkurTerakhir < INTERVAL_UKUR_MS) {
    return;
  }
  float detikJendela = (sekarang - waktuUkurTerakhir) / 1000.0f;
  waktuUkurTerakhir = sekarang;

  // Salin penghitung pulsa secara atomik (interrupt dimatikan sebentar).
  noInterrupts();
  uint32_t pulsaSekarang = jumlahPulsa;
  interrupts();
  uint32_t pulsaJendela = pulsaSekarang - pulsaTerakhir;
  pulsaTerakhir = pulsaSekarang;

  float debit = pulsaKeDebit(pulsaJendela, detikJendela);
  totalLiter += pulsaJendela / PULSA_PER_LITER;
  bool airMengalir = debit > DEBIT_MINIMAL;
  digitalWrite(PIN_LED_HIJAU, airMengalir ? HIGH : LOW);

  if (!sedangTampilReset) {
    tampilkanLcd(debit, totalLiter);
  }

  Serial.print("Debit: ");
  Serial.print(debit, 2);
  Serial.print(" L/mnt  Total: ");
  Serial.print(totalLiter, 2);
  Serial.println(" L");
}
