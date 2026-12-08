#include <Wire.h>
#include <BH1750.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_INA219.h>

const int SOIL_PIN = 34;
const int RELAY_1 = 26;
const int RELAY_2 = 27;

const int RELAY_NYALA = LOW;
const int RELAY_MATI = HIGH;

const int NILAI_KERING = 4095;
const int NILAI_BASAH = 765;
const int BATAS_LEMBAP = 80;

const float FAKTOR_KALIBRASI = 1.0;
const unsigned long TUNDA_RELAY_2 = 60000UL;

BH1750 lightMeter;
LiquidCrystal_I2C lcd(0x27, 16, 2);
Adafruit_INA219 ina219;

bool bhTersedia = false;
bool bhBacaGagal = false;
bool inaBacaanValid = false;
bool inaTersedia = false;
bool relay1Aktif = false;
bool relay2Aktif = false;
bool timerRelay2Aktif = false;

unsigned long mulaiTimer = 0;
unsigned long terakhirSampel = 0;
unsigned long terakhirTampilan = 0;
unsigned long terakhirSerial = 0;

long totalTanah = 0;
int jumlahTanah = 0;
int tanahMentah = 0;
int kelembapan = -1;

float totalLux = 0;
int jumlahLux = 0;
float lux = -1;

float tegangan = 0;
float arus = 0;
float daya = 0;

void aturRelay1(bool nyala) {
  if (relay1Aktif == nyala) return;

  relay1Aktif = nyala;
  digitalWrite(RELAY_1, nyala ? RELAY_NYALA : RELAY_MATI);
}

void aturRelay2(bool nyala) {
  if (relay2Aktif == nyala) return;

  relay2Aktif = nyala;
  digitalWrite(RELAY_2, nyala ? RELAY_NYALA : RELAY_MATI);
}

void tulisLCD(byte baris, String teks) {
  teks = teks.substring(0, 16);

  while (teks.length() < 16) {
    teks += " ";
  }

  lcd.setCursor(0, baris);
  lcd.print(teks);
}

String kondisiCahaya(float nilaiLux) {
  if (nilaiLux < 5000) return "MENDUNG";
  if (nilaiLux <= 20000) return "BERAWAN";
  return "CERAH";
}

void perbaruiRelay() {
  // Tunggu sampai pembacaan tanah pertama tersedia
  if (kelembapan < 0) return;

  if (kelembapan < BATAS_LEMBAP) {
    aturRelay1(true);
    aturRelay2(true);
    timerRelay2Aktif = false;
  } else {
    // Pompa langsung dimatikan setelah batas terdeteksi
    aturRelay1(false);

    // Mulai timer hanya jika relay 2 masih menyala
    if (relay2Aktif && !timerRelay2Aktif) {
      mulaiTimer = millis();
      timerRelay2Aktif = true;
    }

    if (
      timerRelay2Aktif &&
      millis() - mulaiTimer >= TUNDA_RELAY_2
    ) {
      aturRelay2(false);
      timerRelay2Aktif = false;
    }
  }
}

void bacaSensor() {
  // Rata-rata tanah dari 10 sampel
  totalTanah += analogRead(SOIL_PIN);
  jumlahTanah++;

  if (jumlahTanah >= 10) {
    tanahMentah = totalTanah / jumlahTanah;

    kelembapan = map(
      tanahMentah,
      NILAI_KERING,
      NILAI_BASAH,
      0,
      100
    );

    kelembapan = constrain(kelembapan, 0, 100);

    totalTanah = 0;
    jumlahTanah = 0;
  }

  // Rata-rata cahaya dari 20 sampel
  if (bhTersedia) {
    float hasil = lightMeter.readLightLevel();

    bhBacaGagal = !isfinite(hasil) || hasil < 0;
    if (!bhBacaGagal) {
      totalLux += hasil;
      jumlahLux++;

      if (jumlahLux >= 20) {
        lux = (totalLux / jumlahLux) * FAKTOR_KALIBRASI;
        totalLux = 0;
        jumlahLux = 0;
      }
    } else {
      lux = -1;
      totalLux = 0;
      jumlahLux = 0;
    }
  }
}

void perbaruiTampilan() {
  // Berganti halaman setiap 5 detik
  byte halaman = (millis() / 5000UL) % 3;

  if (halaman == 0) {
    if (lux >= 0) {
      tulisLCD(0, String("Lux: ") + String(lux, 1));
      tulisLCD(1, String("Kondisi:") + kondisiCahaya(lux));
    } else {
      tulisLCD(0, "Cahaya belum ada");
      tulisLCD(1, bhTersedia ? "Menunggu data..." : "BH1750 gagal");
    }
  } else if (halaman == 1) {
    if (kelembapan < 0) {
      tulisLCD(0, "Membaca tanah...");
      tulisLCD(1, "Relay OFF");
      return;
    }

    tulisLCD(0, String("Tanah: ") + kelembapan + "%");

    if (timerRelay2Aktif && relay2Aktif) {
      unsigned long berlalu = millis() - mulaiTimer;
      unsigned long sisa = 0;

      if (berlalu < TUNDA_RELAY_2) {
        sisa = (TUNDA_RELAY_2 - berlalu + 999UL) / 1000UL;
      }

      tulisLCD(1, String("R1:OFF R2:") + sisa + "s");
    } else {
      tulisLCD(
        1,
        String("R1:") + (relay1Aktif ? "ON" : "OFF") +
        " R2:" + (relay2Aktif ? "ON" : "OFF")
      );
    }
  } else {
    if (inaTersedia) {
      tulisLCD(0, String("V: ") + String(tegangan, 2) + " V");
      tulisLCD(1, String("I: ") + String(arus, 1) + " mA");
    } else {
      tulisLCD(0, "INA219 gagal");
      tulisLCD(1, "Cek kabel sensor");
    }
  }
}

void cetakSerial() {
  Serial.print("Soil mentah: ");
  Serial.print(tanahMentah);
  Serial.print(" | Kelembapan: ");

  if (kelembapan >= 0) {
    Serial.print(kelembapan);
    Serial.print("%");
  } else {
    Serial.print("menunggu");
  }

  Serial.print(" | R1: ");
  Serial.print(relay1Aktif ? "NYALA" : "MATI");
  Serial.print(" | R2: ");
  Serial.print(relay2Aktif ? "NYALA" : "MATI");

  if (lux >= 0) {
    Serial.print(" | Lux: ");
    Serial.print(lux, 1);
    Serial.print(" | ");
    Serial.print(kondisiCahaya(lux));
  } else {
    Serial.print(" | Lux belum tersedia");
  }

  if (inaTersedia) {
    Serial.print(" | Tegangan: ");
    Serial.print(tegangan, 2);
    Serial.print(" V | Arus: ");
    Serial.print(arus, 1);
    Serial.print(" mA | Daya: ");
    Serial.print(daya, 1);
    Serial.print(" mW");
  } else {
    Serial.print(" | INA219 gagal");
  }

  Serial.println();
}

void angkaJson(float nilai, bool tersedia, byte presisi) {
  if (tersedia && isfinite(nilai)) Serial.print(nilai, presisi);
  else Serial.print("null");
}

void kirimDashboard() {
  bool tanahSiap = kelembapan >= 0;
  bool luxSiap = bhTersedia && !bhBacaGagal && lux >= 0;
  Serial.print("{\"light_lux\":");
  angkaJson(lux, luxSiap, 2);
  Serial.print(",\"bh1750_ok\":");
  if (!bhTersedia || bhBacaGagal) Serial.print("false");
  else Serial.print(luxSiap ? "true" : "null");
  Serial.print(",\"soil_adc\":"); angkaJson(tanahMentah, tanahSiap, 0);
  Serial.print(",\"soil_percent\":"); angkaJson(kelembapan, tanahSiap, 0);
  Serial.print(",\"soil_ok\":"); Serial.print(tanahSiap ? "true" : "null");
  Serial.print(",\"soil_adc_dry\":"); Serial.print(NILAI_KERING);
  Serial.print(",\"soil_adc_wet\":"); Serial.print(NILAI_BASAH);
  Serial.print(",\"relay_command\":"); Serial.print(relay1Aktif ? "\"ON\"" : "\"OFF\"");
  Serial.print(",\"relay2_on\":"); Serial.print(relay2Aktif ? "true" : "false");
  Serial.print(",\"ina219_ok\":"); Serial.print(inaBacaanValid ? "true" : "false");
  Serial.print(",\"pump_voltage_v\":"); angkaJson(tegangan, inaBacaanValid, 4);
  Serial.print(",\"pump_current_a\":"); angkaJson(arus / 1000.0f, inaBacaanValid, 6);
  Serial.print(",\"pump_power_w\":"); angkaJson(daya / 1000.0f, inaBacaanValid, 6);
  Serial.println("}");
}

void setup() {
  Serial.begin(115200);

  // Kedua relay dimatikan saat program mulai
  digitalWrite(RELAY_1, RELAY_MATI);
  digitalWrite(RELAY_2, RELAY_MATI);
  pinMode(RELAY_1, OUTPUT);
  pinMode(RELAY_2, OUTPUT);

  analogReadResolution(12);
  pinMode(SOIL_PIN, INPUT);

  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();
  tulisLCD(0, "Sistem mulai");
  tulisLCD(1, "Relay OFF");

  bhTersedia = lightMeter.begin(
    BH1750::CONTINUOUS_HIGH_RES_MODE,
    0x23,
    &Wire
  );

  inaTersedia = ina219.begin(&Wire);

  Serial.print("BH1750: ");
  Serial.println(bhTersedia ? "OK" : "GAGAL");
  Serial.print("INA219: ");
  Serial.println(inaTersedia ? "OK" : "GAGAL");
}

void loop() {
  unsigned long sekarang = millis();

  if (sekarang - terakhirSampel >= 200UL) {
    terakhirSampel = sekarang;
    bacaSensor();
  }

  // Timer diperiksa terus, tidak menunggu pergantian halaman
  perbaruiRelay();

  if (sekarang - terakhirSerial >= 1000UL) {
    terakhirSerial = sekarang;

    if (inaTersedia) {
      tegangan = ina219.getBusVoltage_V();
      bool voltValid = ina219.success();
      arus = ina219.getCurrent_mA();
      bool arusValid = ina219.success();
      daya = ina219.getPower_mW();
      inaBacaanValid = voltValid && arusValid && ina219.success()
                       && isfinite(tegangan) && isfinite(arus) && isfinite(daya);
    }

    cetakSerial();
    kirimDashboard();
  }

  if (sekarang - terakhirTampilan >= 500UL) {
    terakhirTampilan = sekarang;
    perbaruiTampilan();
  }
}
