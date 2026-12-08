#include <Wire.h>
#include <Preferences.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>
#include <Adafruit_INA219.h>

// Sketch dashboard berbasis sketch pengguna 12 November 2026.
// Rumus kalibrasi, nilai Preferences, dan logika relay 79/80% dipertahankan.

const int PIN_SOIL  = 34;
const int PIN_RELAY = 26;
const bool RELAY_ACTIVE_LOW = true;

const float BATAS_ON  = 79.0;  // ON jika soil < 79%
const float BATAS_OFF = 80.0;  // OFF jika soil >= 80%

Preferences simpan;
hd44780_I2Cexp lcd;
Adafruit_INA219 ina219;

int adcKering = -1;
int adcBasah = -1;
float koreksiVolt = 0.0;
float faktorArus = 1.0;

bool diizinkan = false;
bool permintaanPompa = false;
bool pompaOn = false;
bool halamanListrik = false;

unsigned long waktuBaca = 0;
unsigned long waktuHalaman = 0;

void setPompa(bool nyala) {
  pompaOn = nyala;
  digitalWrite(PIN_RELAY,
    RELAY_ACTIVE_LOW ? (nyala ? LOW : HIGH)
                     : (nyala ? HIGH : LOW));
}

int bacaSoil() {
  long total = 0;
  for (int i = 0; i < 20; i++) {
    total += analogRead(PIN_SOIL);
    delay(5);
  }
  return total / 20;
}

bool kalibrasiSoilValid() {
  return adcKering >= 0 && adcKering <= 4095 &&
         adcBasah >= 0 && adcBasah <= 4095 &&
         abs(adcKering - adcBasah) >= 100;
}

float hitungSoil(int adc) {
  float persen = 100.0f * (adc - adcKering)
               / (adcBasah - adcKering);
  return constrain(persen, 0.0f, 100.0f);
}

void tulisLCD(int baris, const char* teks) {
  lcd.setCursor(0, baris);
  lcd.print("                ");
  lcd.setCursor(0, baris);
  lcd.print(teks);
}

void matikanIzin() {
  diizinkan = false;
  simpan.putBool("arm", false);
  setPompa(false);
}

// Satu objek JSON utuh per baris. Nilai yang belum ada selalu null, bukan nol.
void kirimJsonGagalIna() {
  Serial.println(
    "{\"soil_percent\":null,\"soil_adc\":null,"
    "\"relay_command\":\"OFF\",\"pump_voltage_v\":null,"
    "\"pump_current_a\":null,\"pump_power_w\":null,"
    "\"ina219_ok\":false,\"soil_ok\":null,"
    "\"soil_adc_dry\":null,\"soil_adc_wet\":null,"
    "\"automation_armed\":false}"
  );
}

void kirimJsonKalibrasiBelumAda(int adc) {
  Serial.print("{\"soil_percent\":null,\"soil_adc\":");
  Serial.print(adc);
  Serial.print(",\"relay_command\":\"OFF\",\"pump_voltage_v\":null,");
  Serial.print("\"pump_current_a\":null,\"pump_power_w\":null,");
  Serial.print("\"ina219_ok\":true,\"soil_ok\":false,");
  Serial.print("\"soil_adc_dry\":");
  if (adcKering >= 0) Serial.print(adcKering); else Serial.print("null");
  Serial.print(",\"soil_adc_wet\":");
  if (adcBasah >= 0) Serial.print(adcBasah); else Serial.print("null");
  Serial.print(",\"automation_armed\":");
  Serial.print(diizinkan ? "true" : "false");
  Serial.println("}");
}

void cetakJsonAngka(float nilai, int desimal) {
  if (isfinite(nilai)) Serial.print(nilai, desimal);
  else Serial.print("null");
}

void kirimJsonSampel(int adc, float soil, float volt, float arus, float daya) {
  bool inaValid = isfinite(volt) && isfinite(arus) && isfinite(daya);
  Serial.print("{\"soil_percent\":"); cetakJsonAngka(soil, 2);
  Serial.print(",\"soil_adc\":"); Serial.print(adc);
  Serial.print(",\"relay_command\":\""); Serial.print(pompaOn ? "ON" : "OFF");
  Serial.print("\",\"pump_voltage_v\":"); cetakJsonAngka(volt, 3);
  Serial.print(",\"pump_current_a\":"); cetakJsonAngka(arus, 4);
  Serial.print(",\"pump_power_w\":"); cetakJsonAngka(daya, 3);
  Serial.print(",\"ina219_ok\":"); Serial.print(inaValid ? "true" : "false");
  Serial.print(",\"soil_ok\":true");
  Serial.print(",\"soil_adc_dry\":"); Serial.print(adcKering);
  Serial.print(",\"soil_adc_wet\":"); Serial.print(adcBasah);
  Serial.print(",\"automation_armed\":"); Serial.print(diizinkan ? "true" : "false");
  Serial.println("}");
}

void bacaPerintahSerial() {
  if (!Serial.available()) return;

  String perintah = Serial.readStringUntil('\n');
  perintah.trim();
  perintah.toUpperCase();

  if (perintah == "DRY" || perintah.startsWith("DRY ")) {
    int nilai = (perintah == "DRY")
              ? bacaSoil() : perintah.substring(4).toInt();

    if (nilai >= 0 && nilai <= 4095) {
      matikanIzin();
      adcKering = nilai;
      simpan.putInt("dry", nilai);
      Serial.printf("ADC kering tersimpan: %d\n", adcKering);
    } else {
      Serial.println("Nilai DRY harus 0 sampai 4095.");
    }
  }
  else if (perintah == "WET" || perintah.startsWith("WET ")) {
    int nilai = (perintah == "WET")
              ? bacaSoil() : perintah.substring(4).toInt();

    if (nilai >= 0 && nilai <= 4095) {
      matikanIzin();
      adcBasah = nilai;
      simpan.putInt("wet", nilai);
      Serial.printf("ADC basah tersimpan: %d\n", adcBasah);
    } else {
      Serial.println("Nilai WET harus 0 sampai 4095.");
    }
  }
  else if (perintah.startsWith("VOFF ")) {
    float nilai = perintah.substring(5).toFloat();
    if (nilai > -2.0 && nilai < 2.0) {
      koreksiVolt = nilai;
      simpan.putFloat("voff", nilai);
      Serial.printf("Koreksi tegangan: %.3f V\n", koreksiVolt);
    }
  }
  else if (perintah.startsWith("ISCALE ")) {
    float nilai = perintah.substring(7).toFloat();
    if (nilai > 0.0 && nilai < 10.0) {
      faktorArus = nilai;
      simpan.putFloat("iscale", nilai);
      Serial.printf("Faktor arus: %.4f\n", faktorArus);
    }
  }
  else if (perintah == "ARM") {
    if (kalibrasiSoilValid()) {
      diizinkan = true;
      simpan.putBool("arm", true);
      Serial.println("Otomatisasi pompa AKTIF.");
    } else {
      Serial.println("Isi nilai DRY dan WET yang valid dahulu.");
    }
  }
  else if (perintah == "STOP") {
    matikanIzin();
    Serial.println("Otomatisasi pompa NONAKTIF.");
  }
  else if (perintah == "STATUS") {
    Serial.printf(
      "DRY:%d WET:%d VOFF:%.3f ISCALE:%.4f ARM:%s\n",
      adcKering, adcBasah, koreksiVolt, faktorArus,
      diizinkan ? "YA" : "TIDAK"
    );
  }
  else {
    Serial.println(
      "Perintah: DRY, WET, DRY angka, WET angka, "
      "VOFF angka, ISCALE angka, ARM, STOP, STATUS"
    );
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(100);

  digitalWrite(PIN_RELAY, RELAY_ACTIVE_LOW ? HIGH : LOW);
  pinMode(PIN_RELAY, OUTPUT);
  setPompa(false);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_SOIL, ADC_11db);
  Wire.begin(21, 22);

  if (lcd.begin(16, 2) != 0) {
    Serial.println("LCD tidak terdeteksi.");
    while (true) delay(1000);
  }
  lcd.backlight();

  if (!ina219.begin()) {
    tulisLCD(0, "INA219 gagal");
    Serial.println("INA219 tidak terdeteksi.");
    // Diagnostik saja: relay tetap OFF dan logika pengendalian tidak dilanjutkan.
    while (true) {
      kirimJsonGagalIna();
      delay(1000);
    }
  }
  ina219.setCalibration_32V_2A();

  if (!simpan.begin("hybrid12v", false)) {
    tulisLCD(0, "Memori gagal");
    Serial.println("Penyimpanan kalibrasi gagal.");
    while (true) delay(1000);
  }

  adcKering = simpan.getInt("dry", -1);
  adcBasah = simpan.getInt("wet", -1);
  koreksiVolt = simpan.getFloat("voff", 0.0);
  faktorArus = simpan.getFloat("iscale", 1.0);
  diizinkan = simpan.getBool("arm", false);

  Serial.println("Ketik STATUS untuk melihat kalibrasi.");
  Serial.println("Ketik STOP untuk mematikan otomatisasi.");
}

void loop() {
  bacaPerintahSerial();
  unsigned long sekarang = millis();

  if (sekarang - waktuHalaman >= 2500) {
    waktuHalaman = sekarang;
    halamanListrik = !halamanListrik;
  }

  if (sekarang - waktuBaca < 500) return;
  waktuBaca = sekarang;
  int adc = bacaSoil();

  if (!kalibrasiSoilValid()) {
    setPompa(false);
    tulisLCD(0, "Isi DRY & WET");
    tulisLCD(1, "di Serial Mon.");
    Serial.printf("ADC sekarang: %d | Kalibrasi soil belum tersimpan\n", adc);
    kirimJsonKalibrasiBelumAda(adc);
    return;
  }

  float soil = hitungSoil(adc);
  if (soil < BATAS_ON) {
    permintaanPompa = true;
  } else if (soil >= BATAS_OFF) {
    permintaanPompa = false;
  }
  // Pada 79% sampai <80%, kondisi sebelumnya dipertahankan.

  setPompa(diizinkan && permintaanPompa);

  // Tegangan bus INA219 berada pada sisi pompa (VIN-).
  float voltPompa = ina219.getBusVoltage_V() + koreksiVolt;
  float arusPompa_A = (ina219.getCurrent_mA() / 1000.0f) * faktorArus;
  float dayaPompa_W = voltPompa * arusPompa_A;

  // Log lama dipertahankan untuk debugging; dashboard mengabaikannya.
  Serial.printf(
    "ADC:%d | Soil:%.1f%% | Pompa:%s | V:%.3f V | I:%.3f A | P:%.2f W\n",
    adc, soil, pompaOn ? "ON" : "OFF", voltPompa, arusPompa_A, dayaPompa_W
  );
  kirimJsonSampel(adc, soil, voltPompa, arusPompa_A, dayaPompa_W);

  char baris1[17];
  char baris2[17];
  if (!halamanListrik) {
    snprintf(baris1, sizeof(baris1), "Soil: %5.1f%%", soil);
    snprintf(baris2, sizeof(baris2), "Pompa: %s", pompaOn ? "ON" : "OFF");
  } else {
    snprintf(baris1, sizeof(baris1), "V:%.2f I:%.2fA", voltPompa, arusPompa_A);
    snprintf(baris2, sizeof(baris2), "Daya: %.2f W", dayaPompa_W);
  }
  tulisLCD(0, baris1);
  tulisLCD(1, baris2);
}

