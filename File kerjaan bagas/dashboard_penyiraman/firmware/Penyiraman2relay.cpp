// Penyiram dua relay. USB Serial 115200 untuk dashboard lokal.
// Kendali otomatis tetap berjalan meskipun dashboard ditutup.
#include <math.h>
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <LiquidCrystal_I2C.h>
#include <BH1750.h>

// Pin ESP32
#define SDA_PIN     21
#define SCL_PIN     22
#define SOIL_PIN    34
#define RELAY1_PIN  26
#define RELAY2_PIN  27

// Modul relay aktif LOW
#define RELAY_ON    LOW
#define RELAY_OFF   HIGH

// Perangkat I2C
Adafruit_INA219 ina219(0x40);
LiquidCrystal_I2C lcd(0x27, 16, 2);
BH1750 lightMeter;

// Kalibrasi INA219
const float VOLTAGE_GAIN = 1.014286;
const float CURRENT_GAIN = 1.0;
const float CURRENT_OFFSET_MA = 0.0;

// Kalibrasi sensor tanah
const int SOIL_DRY = 4095;
const int SOIL_WET = 1420;

// Deteksi sensor terlepas mengandalkan resistor
// pull-down 100 kΩ dari GPIO34 ke GND.
const int SOIL_VALID_MIN = 500;
const int SOIL_VALID_MAX = 4095;

// Ambang status tanah dan kendali pompa
const int MOIST_THRESHOLD    = 80;
const int PUMP_ON_THRESHOLD  = 75;
const int PUMP_OFF_THRESHOLD = 80;

// Relay 2 tetap menyala selama 60 detik
// setelah relay 1 mati karena tanah lembap.
const unsigned long RELAY2_OFF_DELAY = 60000UL;

// Klasifikasi cahaya
const float LUX_MENDUNG_MAX = 5000.0;
const float LUX_BERAWAN_MAX = 20000.0;

// Jumlah sampel untuk menghitung rata-rata
const int INA_SAMPLE_COUNT  = 20;  // Sebelumnya 100
const int SOIL_SAMPLE_COUNT = 20;

// Status sistem
bool bh1750Ready = false;
bool relay1On = false;
bool relay2On = false;

bool relay2OffDelayActive = false;
unsigned long relay2OffStartTime = 0;

// Halaman LCD
byte lcdPage = 0;
unsigned long lastPageChange = 0;
const unsigned long PAGE_INTERVAL = 3000;

// ==================================================
// FUNGSI RELAY DAN LCD
// ==================================================

void setRelay1(bool state) {
  relay1On = state;

  if (relay1On) {
    digitalWrite(RELAY1_PIN, RELAY_ON);
  } else {
    digitalWrite(RELAY1_PIN, RELAY_OFF);
  }
}

void setRelay2(bool state) {
  relay2On = state;

  if (relay2On) {
    digitalWrite(RELAY2_PIN, RELAY_ON);
  } else {
    digitalWrite(RELAY2_PIN, RELAY_OFF);
  }
}

// Satu baris JSON untuk dashboard. Baris teks tetap bisa dibaca di Serial Monitor.
void angkaDashboard(float nilai, bool valid, int desimal) {
  if (valid && isfinite(nilai)) Serial.print(nilai, desimal);
  else Serial.print("null");
}

void kirimDashboard(int raw, int persen, bool tanahOk, bool inaOk,
                    float volt, float ampere, float lux) {
  const bool cahayaOk = bh1750Ready && isfinite(lux) && lux >= 0;
  inaOk = inaOk && isfinite(volt) && isfinite(ampere);
  Serial.print("{\"soil_adc\":"); Serial.print(raw);
  Serial.print(",\"soil_percent\":"); angkaDashboard(persen, tanahOk, 0);
  Serial.print(",\"soil_ok\":"); Serial.print(tanahOk ? "true" : "false");
  Serial.print(",\"soil_adc_dry\":"); Serial.print(SOIL_DRY);
  Serial.print(",\"soil_adc_wet\":"); Serial.print(SOIL_WET);
  Serial.print(",\"relay_command\":"); Serial.print(relay1On ? "\"ON\"" : "\"OFF\"");
  Serial.print(",\"relay2_on\":"); Serial.print(relay2On ? "true" : "false");
  Serial.print(",\"ina219_ok\":"); Serial.print(inaOk ? "true" : "false");
  Serial.print(",\"pump_voltage_v\":"); angkaDashboard(volt, inaOk, 4);
  Serial.print(",\"pump_current_a\":"); angkaDashboard(ampere, inaOk, 6);
  // Daya dihitung dari tegangan dan arus rata-rata yang sudah dikalibrasi.
  Serial.print(",\"pump_power_w\":"); angkaDashboard(volt * ampere, inaOk, 6);
  Serial.print(",\"bh1750_ok\":"); Serial.print(cahayaOk ? "true" : "false");
  Serial.print(",\"light_lux\":"); angkaDashboard(lux, cahayaOk, 2);
  Serial.println("}");
}

void clearLcdLine(byte row) {
  lcd.setCursor(0, row);
  lcd.print("                ");
}

// ==================================================
// SETUP
// ==================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);

  setRelay1(false);
  setRelay2(false);

  Wire.begin(SDA_PIN, SCL_PIN);

  lcd.init();
  lcd.backlight();
  lcd.clear();

  lcd.setCursor(0, 0);
  lcd.print("Memulai sistem");
  lcd.setCursor(0, 1);
  lcd.print("R1 OFF R2 OFF");

  // Konfigurasi ADC sensor tanah
  pinMode(SOIL_PIN, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_PIN, ADC_11db);

  // Inisialisasi INA219
  if (!ina219.begin()) {
    Serial.println("INA219 tidak ditemukan!");

    setRelay1(false);
    setRelay2(false);

    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("INA219 ERROR");
    lcd.setCursor(0, 1);
    lcd.print("Relay OFF");

    while (true) {
      // Tidak melanjutkan otomatisasi bila INA219 gagal saat mulai.
      Serial.println("{\"ina219_ok\":false,\"relay_command\":\"OFF\",\"relay2_on\":false}");
      delay(1000);
    }
  }

  ina219.setCalibration_32V_2A();
  Serial.println("INA219 ditemukan.");

  // BH1750 menggunakan alamat 0x23 saat ADDR terhubung ke GND.
  bh1750Ready = lightMeter.begin(
    BH1750::CONTINUOUS_HIGH_RES_MODE,
    0x23,
    &Wire
  );

  if (bh1750Ready) {
    Serial.println("BH1750 ditemukan.");
  } else {
    Serial.println("BH1750 tidak ditemukan.");
  }

  delay(1500);
  lcd.clear();
  Serial.println("Sistem siap.");
}

// ==================================================
// LOOP
// ==================================================

void loop() {
  // 1. Baca sensor tanah
  long soilSum = 0;

  for (int i = 0; i < SOIL_SAMPLE_COUNT; i++) {
    soilSum += analogRead(SOIL_PIN);
    delay(5);
  }

  int soilRaw = soilSum / SOIL_SAMPLE_COUNT;

  bool soilSensorValid =
    soilRaw >= SOIL_VALID_MIN &&
    soilRaw <= SOIL_VALID_MAX;

  int soilPercent = map(soilRaw, SOIL_DRY, SOIL_WET, 0, 100);
  soilPercent = constrain(soilPercent, 0, 100);

  bool soilIsMoist = soilPercent >= MOIST_THRESHOLD;

  // 2. Kendalikan relay
  bool previousRelay1State = relay1On;
  bool previousRelay2State = relay2On;

  if (!soilSensorValid) {
    // Pembacaan di luar rentang. Matikan kedua relay.
    setRelay1(false);
    setRelay2(false);
    relay2OffDelayActive = false;
  }
  else if (soilPercent <= PUMP_ON_THRESHOLD) {
    // Kelembapan 75% atau kurang.
    // Nyalakan kedua relay dan batalkan timer R2.
    setRelay1(true);
    setRelay2(true);
    relay2OffDelayActive = false;
  }
  else if (soilPercent >= PUMP_OFF_THRESHOLD) {
    // Kelembapan 80% atau lebih.
    // Mulai timer R2 hanya saat R1 beralih dari ON ke OFF.
    if (relay1On) {
      setRelay1(false);

      if (relay2On) {
        relay2OffDelayActive = true;
        relay2OffStartTime = millis();
      }
    }
  }

  // Pada 76–79%, R1 mempertahankan status sebelumnya.
  // Timer R2 tetap berjalan jika sudah aktif.

  // 3. Periksa timer relay 2
  if (relay2OffDelayActive) {
    unsigned long elapsed = millis() - relay2OffStartTime;

    if (elapsed >= RELAY2_OFF_DELAY) {
      setRelay2(false);
      relay2OffDelayActive = false;
    }
  }

  // Tunggu kontak stabil hanya saat status relay berubah.
  if (relay1On != previousRelay1State ||
      relay2On != previousRelay2State) {
    delay(300);
  }

  // 4. Hitung sisa waktu relay 2
  unsigned long relay2RemainingSeconds = 0;

  if (relay2OffDelayActive) {
    unsigned long elapsed = millis() - relay2OffStartTime;

    if (elapsed < RELAY2_OFF_DELAY) {
      relay2RemainingSeconds =
        (RELAY2_OFF_DELAY - elapsed + 999) / 1000;
    }
  }

  // 5. Baca tegangan dan arus dari INA219
  bool inaOk = true;
  float busSum = 0.0;
  float currentSum = 0.0;

  for (int i = 0; i < INA_SAMPLE_COUNT; i++) {
    busSum += ina219.getBusVoltage_V();
    if (!ina219.success()) inaOk = false;
    currentSum += ina219.getCurrent_mA();
    if (!ina219.success()) inaOk = false;
    delay(5);
  }

  float busAverage_V = busSum / INA_SAMPLE_COUNT;
  float currentAverage_mA = currentSum / INA_SAMPLE_COUNT;

  float pumpVoltage_V = busAverage_V * VOLTAGE_GAIN;
  float pumpCurrent_mA =
    (currentAverage_mA - CURRENT_OFFSET_MA) * CURRENT_GAIN;

  if (pumpCurrent_mA > -0.6 && pumpCurrent_mA < 0.6) {
    pumpCurrent_mA = 0.0;
  }

  float pumpCurrent_A = pumpCurrent_mA / 1000.0;

  // Simpan pembacaan juga saat R1 OFF agar arus tak terduga bisa terdeteksi.
  const float dashboardVolt = pumpVoltage_V;
  const float dashboardAmpere = pumpCurrent_A;

  // INA219 mengukur beban relay 1.
  // Saat R1 OFF, nilai yang ditampilkan dipaksa menjadi nol.
  if (!relay1On) {
    pumpVoltage_V = 0.0;
    pumpCurrent_A = 0.0;
  }

  // 6. Baca sensor cahaya BH1750
  float lightLux = -1.0;

  if (bh1750Ready) {
    lightLux = lightMeter.readLightLevel();
  }

  // 7. Tentukan status cahaya
  const char* lightStatus = "ERROR";

  if (lightLux >= 0 && lightLux < LUX_MENDUNG_MAX) {
    lightStatus = "MENDUNG";
  }
  else if (lightLux >= LUX_MENDUNG_MAX &&
           lightLux <= LUX_BERAWAN_MAX) {
    lightStatus = "BERAWAN";
  }
  else if (lightLux > LUX_BERAWAN_MAX) {
    lightStatus = "CERAH";
  }

  // 8. Cetak data ke Serial Monitor
  // Ukur selang waktu antara awal pencetakan dua baris.
  static bool adaBarisSebelumnya = false;
  static unsigned long waktuBarisSebelumnya = 0;
  const unsigned long sekarang = millis();

  Serial.print("Jeda: ");

  if (adaBarisSebelumnya) {
    Serial.print(sekarang - waktuBarisSebelumnya);
    Serial.print(" ms");
  } else {
    Serial.print("-");
  }

  waktuBarisSebelumnya = sekarang;
  adaBarisSebelumnya = true;

  Serial.print(" | ");
  Serial.print("R1:");
  Serial.print(relay1On ? "ON" : "OFF");

  Serial.print(" | R2:");
  Serial.print(relay2On ? "ON" : "OFF");

  if (relay2OffDelayActive) {
    Serial.print(" (mati dalam ");
    Serial.print(relay2RemainingSeconds);
    Serial.print(" detik)");
  }

  Serial.print(" | Tegangan pompa: ");
  Serial.print(pumpVoltage_V, 2);

  Serial.print(" V | Arus pompa: ");
  Serial.print(pumpCurrent_A, 3);

  Serial.print(" A | Tanah raw: ");
  Serial.print(soilRaw);

  Serial.print(" | Kelembapan: ");

  if (soilSensorValid) {
    Serial.print(soilPercent);
    Serial.print("% | ");

    if (soilIsMoist) {
      Serial.print("LEMBAP");
    } else {
      Serial.print("KERING");
    }
  } else {
    Serial.print("SENSOR ERROR");
  }

  Serial.print(" | Cahaya: ");

  if (lightLux >= 0) {
    Serial.print(lightLux, 1);
    Serial.print(" lux | Cuaca: ");
    Serial.println(lightStatus);
  } else {
    Serial.println("BH1750 ERROR");
  }

  kirimDashboard(soilRaw, soilPercent, soilSensorValid, inaOk,
                 dashboardVolt, dashboardAmpere, lightLux);

  // 9. Ganti halaman LCD setiap 3 detik
  if (millis() - lastPageChange >= PAGE_INTERVAL) {
    lastPageChange = millis();
    lcdPage++;

    if (lcdPage > 2) {
      lcdPage = 0;
    }

    lcd.clear();
  }

  // Halaman 1 menampilkan relay, tegangan, dan arus.
  if (lcdPage == 0) {
    clearLcdLine(0);
    lcd.setCursor(0, 0);

    lcd.print("R1:");
    lcd.print(relay1On ? "ON " : "OFF");

    lcd.print(" R2:");
    lcd.print(relay2On ? "ON" : "OFF");

    clearLcdLine(1);
    lcd.setCursor(0, 1);

    lcd.print("V:");
    lcd.print(pumpVoltage_V, 1);

    lcd.print(" I:");
    lcd.print(pumpCurrent_A, 2);
  }

  // Halaman 2 menampilkan kelembapan dan timer R2.
  else if (lcdPage == 1) {
    clearLcdLine(0);
    lcd.setCursor(0, 0);

    if (soilSensorValid) {
      lcd.print("Tanah:");
      lcd.print(soilPercent);
      lcd.print("%");

      if (soilIsMoist) {
        lcd.print(" L");
      } else {
        lcd.print(" K");
      }
    } else {
      lcd.print("SENSOR ERROR");
    }

    clearLcdLine(1);
    lcd.setCursor(0, 1);

    if (relay2OffDelayActive) {
      lcd.print("R2 mati:");
      lcd.print(relay2RemainingSeconds);
      lcd.print("s");
    } else {
      lcd.print("R1:");
      lcd.print(relay1On ? "ON " : "OFF");

      lcd.print(" R2:");
      lcd.print(relay2On ? "ON" : "OFF");
    }
  }

  // Halaman 3 menampilkan intensitas dan status cahaya.
  else {
    clearLcdLine(0);
    lcd.setCursor(0, 0);
    lcd.print("L:");

    if (lightLux >= 0) {
      lcd.print(lightLux, 0);
      lcd.print(" lux");
    } else {
      lcd.print("ERROR");
    }

    clearLcdLine(1);
    lcd.setCursor(0, 1);
    lcd.print("Status:");

    if (lightLux >= 0) {
      lcd.print(lightStatus);
    } else {
      lcd.print("ERROR");
    }
  }
}