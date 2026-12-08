#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_INA219.h>

const int SOIL_PIN = 34;
const int RELAY_1  = 26;
const int RELAY_2  = 27;

// Kalibrasi sensor soil
const int NILAI_KERING = 4095;
const int NILAI_BASAH  = 765;
const int BATAS_LEMBAP = 80;

// Modul relay aktif LOW
const int RELAY_NYALA = LOW;
const int RELAY_MATI  = HIGH;

// Relay 2 mati satu menit setelah mencapai 80%
const unsigned long TUNDA_RELAY_2 = 60000UL;

LiquidCrystal_I2C lcd(0x27, 16, 2);
Adafruit_INA219 ina219;

bool relay1Aktif = false;
bool relay2Aktif = false;
bool timerRelay2Aktif = false;
bool inaTersedia = false;

unsigned long waktuMulaiTimer = 0;

void aturRelay1(bool nyala) {
  relay1Aktif = nyala;
  digitalWrite(RELAY_1, nyala ? RELAY_NYALA : RELAY_MATI);
}

void aturRelay2(bool nyala) {
  relay2Aktif = nyala;
  digitalWrite(RELAY_2, nyala ? RELAY_NYALA : RELAY_MATI);
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);

  pinMode(RELAY_1, OUTPUT);
  pinMode(RELAY_2, OUTPUT);

  aturRelay1(false);
  aturRelay2(false);

  // SDA = GPIO 21, SCL = GPIO 22
  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();

  inaTersedia = ina219.begin();

  lcd.setCursor(0, 0);
  lcd.print("Sistem Soil");

  lcd.setCursor(0, 1);
  if (inaTersedia) {
    lcd.print("INA219 siap");
  } else {
    lcd.print("INA219 gagal");
  }

  delay(2000);
  lcd.clear();
}

void loop() {
  // ==========================
  // Baca sensor kelembapan
  // ==========================
  long total = 0;
  const int jumlahSampel = 10;

  for (int i = 0; i < jumlahSampel; i++) {
    total += analogRead(SOIL_PIN);
    delay(20);
  }

  int nilaiMentah = total / jumlahSampel;

  int kelembapan = map(
    nilaiMentah,
    NILAI_KERING,
    NILAI_BASAH,
    0,
    100
  );

  kelembapan = constrain(kelembapan, 0, 100);

  // ==========================
  // Atur relay
  // ==========================
  if (kelembapan < BATAS_LEMBAP) {
    // Di bawah 80%: kedua relay menyala
    aturRelay1(true);
    aturRelay2(true);
    timerRelay2Aktif = false;
  } else {
    // 80% atau lebih: relay 1 langsung mati
    aturRelay1(false);

    // Relay 2 tetap menyala selama satu menit
    if (relay2Aktif && !timerRelay2Aktif) {
      timerRelay2Aktif = true;
      waktuMulaiTimer = millis();
    }

    if (
      relay2Aktif &&
      timerRelay2Aktif &&
      millis() - waktuMulaiTimer >= TUNDA_RELAY_2
    ) {
      aturRelay2(false);
      timerRelay2Aktif = false;
    }
  }

  // ==========================
  // Baca INA219 pada relay 1
  // ==========================
  float teganganBeban = 0.0;
  float arus_mA = 0.0;
  float daya_mW = 0.0;

  if (inaTersedia) {
    float teganganBus = ina219.getBusVoltage_V();
    float teganganShunt_mV = ina219.getShuntVoltage_mV();

    teganganBeban = teganganBus + (teganganShunt_mV / 1000.0);
    arus_mA = ina219.getCurrent_mA();
    daya_mW = ina219.getPower_mW();
  }

  // ==========================
  // Serial Monitor
  // ==========================
  Serial.print("Soil: ");
  Serial.print(nilaiMentah);
  Serial.print(" | ");
  Serial.print(kelembapan);
  Serial.print("% | R1: ");
  Serial.print(relay1Aktif ? "NYALA" : "MATI");
  Serial.print(" | R2: ");
  Serial.print(relay2Aktif ? "NYALA" : "MATI");

  if (inaTersedia) {
    Serial.print(" | Tegangan: ");
    Serial.print(teganganBeban, 2);
    Serial.print(" V | Arus: ");
    Serial.print(arus_mA, 1);
    Serial.print(" mA | Daya: ");
    Serial.print(daya_mW, 1);
    Serial.println(" mW");
  } else {
    Serial.println(" | INA219 tidak terdeteksi");
  }

  // ==========================
  // LCD berganti halaman
  // setiap 3 detik
  // ==========================
  bool halamanINA = ((millis() / 3000UL) % 2 == 1);

  if (!halamanINA) {
    // Halaman soil dan relay
    lcd.setCursor(0, 0);
    lcd.print("Soil:");
    lcd.print(kelembapan);
    lcd.print("% ");
    lcd.print(
      kelembapan >= BATAS_LEMBAP ? "LEMBAB" : "KERING"
    );
    lcd.print("   ");

    lcd.setCursor(0, 1);

    if (timerRelay2Aktif && relay2Aktif) {
      unsigned long berlalu = millis() - waktuMulaiTimer;
      unsigned long sisaDetik =
        (TUNDA_RELAY_2 - berlalu + 999UL) / 1000UL;

      lcd.print("R1:OFF R2:");
      lcd.print(sisaDetik);
      lcd.print("s ");
    } else {
      lcd.print("R1:");
      lcd.print(relay1Aktif ? "ON " : "OFF");
      lcd.print(" R2:");
      lcd.print(relay2Aktif ? "ON " : "OFF");
      lcd.print(" ");
    }
  } else {
    // Halaman pengukuran INA219
    lcd.setCursor(0, 0);

    if (inaTersedia) {
      lcd.print("V:");
      lcd.print(teganganBeban, 2);
      lcd.print("V       ");

      lcd.setCursor(0, 1);
      lcd.print("I:");
      lcd.print(arus_mA, 0);
      lcd.print("mA       ");
    } else {
      lcd.print("INA219 gagal    ");
      lcd.setCursor(0, 1);
      lcd.print("Cek kabel I2C   ");
    }
  }

  delay(500);
}