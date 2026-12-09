// Penyiram dua relay. USB Serial 115200 untuk dashboard lokal.
// Kendali otomatis tetap berjalan meskipun dashboard ditutup.
#include <math.h>
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <LiquidCrystal_I2C.h>
#include <BH1750.h>

#include <driver/gpio.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <atomic>

const char WIFI_NAMA[] = "Penyiram-ESP32";
// Buat wifi_secrets.h di folder ini dengan deklarasi: const char WIFI_SANDI[] = "sandi-anda";
#include "wifi_secrets.h"
static_assert(sizeof(WIFI_SANDI) >= 9 && sizeof(WIFI_SANDI) <= 64, "Panjang sandi Wi-Fi 8-63 karakter");
const char HALAMAN[] PROGMEM = R"WEB(<!doctype html>
<html lang="id"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#123931">
<title>Penyiraman · ESP32</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#edf3ef;color:#15362f;font:16px/1.45 system-ui,sans-serif}
main{max-width:610px;margin:auto;padding:24px 16px 40px}h1,h2,p{margin:0}
h1{font-size:28px;letter-spacing:-.7px}h2{font-size:16px}
header,.bar{display:flex;align-items:center;justify-content:space-between;gap:8px;flex-wrap:wrap}
small,.muted{color:#49655c;font-size:14px}.tag{letter-spacing:1.6px;font-size:12px;font-weight:700}
#state{border-radius:20px;padding:6px 10px;background:#ffe5bc;color:#713a13;font-weight:650;font-size:14px}
#state.ok{background:#c6ebd9;color:#14533b}
#clock{margin:6px 0 16px;font-size:14px}section,article{background:white;border-radius:15px;padding:16px}
section{margin:10px 0}.hero{background:#123931;color:white}.hero small{color:#c7e0d4}
b{font-size:23px;letter-spacing:-.6px;font-variant-numeric:tabular-nums}#soil{font-size:44px;color:#c8f391}
.rail{height:6px;background:#3f6058;border-radius:4px;margin:6px 0 12px}#fill{height:100%;background:#c8f391;border-radius:4px}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px}
.grid p{margin:4px 0 0}.unit{font-size:14px;color:#49655c}
.pill{font-weight:700;background:#ecf1ef;color:#405c53;padding:5px 10px;border-radius:9px;display:inline-block}
.on{background:#c7efd8;color:#095836}#warn:not(:empty){background:#fff2d8;color:#683800;padding:12px;border-radius:10px;margin:10px 0}
select,button{padding:9px;font:inherit;border:1px solid #b7ccc3;border-radius:10px;background:white;color:#15362f}
button{width:100%;margin-top:12px;background:#10644f;color:white;font-weight:650}button:disabled{background:#61776e}
svg{width:100%;height:110px;background:linear-gradient(#f0f6f3,#fff);margin:6px 0}#scale{margin-top:10px}
footer{margin-top:14px} .note{display:block;margin-top:10px}
</style>
<main>
<header><div><div class="tag">ESP32 · WI-FI LOKAL</div><h1>Penyiraman</h1></div><span id="state" role="status">Menunggu data</span></header>
<p class="muted" id="clock">Belum ada pembacaan</p>
<p id="warn" role="alert"></p>
<section class="hero"><h2>Kelembapan tanah</h2>
<div class="bar"><div><b id="soil">—</b> %</div><small>ADC <span id="adc">—</span></small></div>
<div class="rail"><div id="fill" style="width:0"></div></div>
<small>Pompa ON ≤75% · OFF ≥80%<br>Pada 76–79%, perintah sebelumnya tetap berlaku.</small></section>
<section><h2>Perintah relay</h2><div class="grid">
<div><p>R1 · Pompa</p><span id="r1" class="pill">—</span></div>
<div><p>R2</p><span id="r2" class="pill">—</span></div></div>
<small id="timer" class="note"> </small></section>
<div class="grid">
<article>Tegangan<p><b id="v">—</b> <span class="unit">V</span></p></article>
<article>Arus<p><b id="a">—</b> <span class="unit">A</span></p></article>
<article>Daya<p><b id="w">—</b> <span class="unit">W</span></p></article>
<article>Cahaya<p><b id="lx">—</b> <span class="unit">lx</span></p></article></div>
<section><div class="bar"><h2>Tren 5 menit</h2>
<select aria-label="Pengukuran" id="plot"><option value="soil_percent">Tanah (%)</option>
<option value="pump_current_a">Arus (A)</option><option value="pump_voltage_v">Tegangan (V)</option>
<option value="pump_power_w">Daya (W)</option><option value="light_lux">Cahaya (lx)</option></select></div>
<p class="muted" id="scale"></p>
<svg viewBox="0 0 300 100" preserveAspectRatio="none" role="img" aria-label="Grafik pengukuran">
<path id="trend" fill="none" stroke="#147359" stroke-linecap="round" stroke-width="2.5" vector-effect="non-scaling-stroke"/></svg>
<div class="bar muted"><span>5 menit lalu</span><span>Sekarang</span></div>
<button id="csv" disabled>Simpan CSV</button>
<small class="note">Tab ini menampung hingga 3.600 pembacaan terbaru selama halaman aktif. Simpan CSV sebelum menutup atau memuat ulang halaman.</small></section>
<footer class="muted">ESP32 mengendalikan pompa secara otomatis. Status ON menunjukkan perintah relay. Pastikan pompa bekerja dengan memeriksa aliran air. Daya dihitung dari tegangan × arus INA219.</footer></main>
<script>
const el=id=>document.getElementById(id), put=(id,v)=>el(id).textContent=v;
const num=(x,d)=>Number.isFinite(x)?x.toFixed(d).replace('.',','):'—';
const rows=[],fields=['soil_adc','soil_percent','soil_ok','relay_command','relay2_on','r2_seconds','pump_voltage_v','pump_current_a','pump_power_w','ina219_ok','light_lux','bh1750_ok'];
let last=null;
function render(s){
  put('soil',num(s.soil_percent,0));put('adc',num(s.soil_adc,0));
  el('fill').style.width=(s.soil_percent||0)+'%';
  put('v',num(s.pump_voltage_v,2));put('a',num(s.pump_current_a,3));
  put('w',num(s.pump_power_w,2));put('lx',num(s.light_lux,1));
  for(const [id,val] of [['r1',s.relay_command],['r2',s.relay2_on==null?null:s.relay2_on?'ON':'OFF']]){
    put(id,val||'—');el(id).className=val==='ON'?'pill on':'pill';
  }
  put('timer',s.r2_seconds!=null?'R2 mati dalam '+s.r2_seconds+' detik.':'');
  const warn=[];
  if(s.soil_ok===false)warn.push('Pembacaan tanah di luar rentang. Kedua relay diperintahkan OFF.');
  if(s.ina219_ok===false)warn.push(s.soil_adc==null?'INA219 gagal saat mulai. Otomatisasi berhenti.':'INA219 gagal dibaca.');
  if(s.bh1750_ok===false)warn.push('BH1750 gagal dibaca.');
  if(s.relay_command==='OFF' && Math.abs(s.pump_current_a)>=0.10)warn.push('Arus terukur saat R1 OFF.');
  put('warn',warn.join(' '));
}
function graph(){
  const t=Date.now(), k=el('plot').value, pts=rows.filter(r=>t-r.t<=300000&&r.t<=t);
  const values=pts.map(r=>r.s[k]).filter(Number.isFinite);
  let path='',prev=null;
  if(values.length){
    const lo=Math.min(...values),hi=Math.max(...values), d=k==='pump_current_a'?3:k==='soil_percent'?0:2;
    put('scale','Min '+num(lo,d)+' · Maks '+num(hi,d));
    for(const r of pts){
      const n=r.s[k]; if(!Number.isFinite(n)){prev=null;continue}
      const x=2+296*(1-(t-r.t)/300000),y=hi===lo?50:94-88*(n-lo)/(hi-lo);
      const join=prev&&r.t>prev.t&&r.t-prev.t<5000&&prev.boot===r.boot;
      path+=(join?'L':'M')+x.toFixed(2)+' '+y.toFixed(2)+(join?'':'l0.01 0');
      prev=r;
    }
  }else put('scale','Belum ada data pada rentang ini.');
  el('trend').setAttribute('d',path);
}
el('plot').onchange=graph;
function clearLive(msg){
  put('state',msg); el('state').className='';render({});
}
async function baca(){
  const ctrl=new AbortController(), t0=Date.now(), id=setTimeout(()=>ctrl.abort(),3000);
  try{
    const response=await fetch('/data',{cache:'no-store',signal:ctrl.signal});
    if(!response.ok)throw Error();
    const x=await response.json(), t=Date.now();
    if(!x.sample)clearLive('Menunggu data');
    else if(!Number.isFinite(x.age_ms)||x.age_ms+t-t0>=5000)clearLive('Data terlambat');
    else if(!last||last.seq!==x.seq||last.boot!==x.boot){
      last={t,s:x.sample,seq:x.seq,boot:x.boot,expires:t0+5000-x.age_ms};
      rows.push(last);if(rows.length>3600)rows.shift();
      render(x.sample);el('state').className='ok';put('state','Terhubung');
      put('clock','Diterima '+new Date(t).toLocaleTimeString('id-ID')+' · jam HP');
      el('csv').disabled=false;put('csv','Simpan CSV · '+rows.length+' sampel');
    }
  }catch(e){clearLive('Koneksi terputus')}
  finally{clearTimeout(id);setTimeout(baca,1000)}
}
function periksa(){
  if(last && el('state').className==='ok' && (Date.now()>=last.expires||Date.now()<last.t))
    clearLive('Data terlambat');
  graph();
}
el('csv').onclick=()=>{
  const lines=['received_utc,boot,seq,'+fields.join(',')];
  for(const r of rows)lines.push([new Date(r.t).toISOString(),r.boot,r.seq,...fields.map(f=>r.s[f])].join(','));
  const url=URL.createObjectURL(new Blob([lines.join('\r\n')],{type:'text/csv;charset=utf-8'}));
  const a=document.createElement('a');a.href=url;a.download='penyiram-'+Date.now()+'.csv';a.click();
  setTimeout(()=>URL.revokeObjectURL(url),30000);
};
document.addEventListener('visibilitychange',periksa);
periksa();setInterval(periksa,1000);baca();
</script></html>
)WEB";

struct SampelWifi {
  uint32_t waktu;
  uint32_t nomor;
  char json[512];
};
QueueHandle_t antrean;
uint32_t sesi;
httpd_handle_t serverWifi = nullptr;
std::atomic<uint32_t> jumlahAkses{0};

// Hanya loop sensor menulis. Task HTTP membaca salinan tanpa menyentuh GPIO/I2C.
class Pencatat : public Print {
  SampelWifi data{};
  size_t n = 0;
public:
  using Print::write;
  size_t write(uint8_t c) override {
    if (c == '\r') return 1;
    if (c == '\n') {
      if (n && n < sizeof(data.json)) {
        data.json[n] = 0;
        data.waktu = millis();
        data.nomor++;
        if (antrean) xQueueOverwrite(antrean, &data);
        Serial.println(data.json);
        static uint32_t logTerakhir = 0;
        if (data.nomor == 1 || millis()-logTerakhir >= 5000UL) {
          logTerakhir = millis();
          if (serverWifi) {
            Serial.printf("Wi-Fi %s | http://%s/ | klien=%u | respons_data=%lu | uptime=%lu\n",
              WIFI_NAMA, WiFi.softAPIP().toString().c_str(),
              (unsigned)WiFi.softAPgetStationNum(), (unsigned long)jumlahAkses.load(), millis());
          } else Serial.println("Wi-Fi gagal dimulai. USB tetap tersedia.");
        }
      }
      n = 0;
    } else if (n < sizeof(data.json)) data.json[n++] = c;
    return 1;
  }
} catatan;

esp_err_t tampilHalaman(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, HALAMAN, sizeof(HALAMAN)-1);
}
esp_err_t tampilData(httpd_req_t* req) {
  SampelWifi x;
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  if (xQueuePeek(antrean, &x, 0) != pdTRUE)
    return httpd_resp_sendstr(req, "{\"sample\":null}");
  char body[640];
  snprintf(body, sizeof(body),
    "{\"boot\":%lu,\"seq\":%lu,\"age_ms\":%lu,\"sample\":%s}",
    (unsigned long)sesi, (unsigned long)x.nomor, (unsigned long)(millis()-x.waktu), x.json);
  esp_err_t hasil = httpd_resp_sendstr(req, body);
  if (hasil == ESP_OK) ++jumlahAkses;
  return hasil;
}

void mulaiWifi() {
  antrean = xQueueCreate(1, sizeof(SampelWifi));
  if (!antrean) return;
  IPAddress ip(192,168,4,1);
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_AP) || !WiFi.softAPConfig(ip, ip, IPAddress(255,255,255,0))
      || !WiFi.softAP(WIFI_NAMA, WIFI_SANDI, 6, false, 4)) {
    WiFi.mode(WIFI_OFF);
    return;
  }
  sesi = esp_random();
  httpd_config_t konfigurasi = HTTPD_DEFAULT_CONFIG();
  konfigurasi.stack_size = 6144;
  konfigurasi.lru_purge_enable = true;
  konfigurasi.send_wait_timeout = 2;
  konfigurasi.recv_wait_timeout = 2;
  if (httpd_start(&serverWifi, &konfigurasi) != ESP_OK) {
    serverWifi = nullptr;
    return;
  }
  httpd_uri_t halaman = {};
  halaman.uri="/"; halaman.method=HTTP_GET; halaman.handler=tampilHalaman;
  httpd_uri_t data = {};
  data.uri="/data"; data.method=HTTP_GET; data.handler=tampilData;
  if (httpd_register_uri_handler(serverWifi,&halaman) != ESP_OK ||
      httpd_register_uri_handler(serverWifi,&data) != ESP_OK) {
    httpd_stop(serverWifi);
    serverWifi = nullptr;
  }
}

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
  if (valid && isfinite(nilai)) catatan.print(nilai, desimal);
  else catatan.print("null");
}

void kirimDashboard(int raw, int persen, bool tanahOk, bool inaOk,
                    float volt, float ampere, float lux) {
  const bool cahayaOk = bh1750Ready && isfinite(lux) && lux >= 0;
  inaOk = inaOk && isfinite(volt) && isfinite(ampere);
  catatan.print("{\"soil_adc\":"); catatan.print(raw);
  catatan.print(",\"soil_percent\":"); angkaDashboard(persen, tanahOk, 0);
  catatan.print(",\"soil_ok\":"); catatan.print(tanahOk ? "true" : "false");
  catatan.print(",\"soil_adc_dry\":"); catatan.print(SOIL_DRY);
  catatan.print(",\"soil_adc_wet\":"); catatan.print(SOIL_WET);
  catatan.print(",\"relay_command\":"); catatan.print(relay1On ? "\"ON\"" : "\"OFF\"");
  catatan.print(",\"relay2_on\":"); catatan.print(relay2On ? "true" : "false");
  catatan.print(",\"ina219_ok\":"); catatan.print(inaOk ? "true" : "false");
  catatan.print(",\"pump_voltage_v\":"); angkaDashboard(volt, inaOk, 4);
  catatan.print(",\"pump_current_a\":"); angkaDashboard(ampere, inaOk, 6);
  // Daya dihitung dari tegangan dan arus rata-rata yang sudah dikalibrasi.
  catatan.print(",\"pump_power_w\":"); angkaDashboard(volt * ampere, inaOk, 6);
  catatan.print(",\"bh1750_ok\":"); catatan.print(cahayaOk ? "true" : "false");
  catatan.print(",\"light_lux\":"); angkaDashboard(lux, cahayaOk, 2);
  catatan.print(",\"r2_seconds\":");
  if (relay2OffDelayActive) {
    unsigned long dt = millis() - relay2OffStartTime;
    catatan.print(dt < RELAY2_OFF_DELAY ? (RELAY2_OFF_DELAY-dt+999)/1000 : 0UL);
  } else catatan.print("null");
  catatan.println("}");
}

void clearLcdLine(byte row) {
  lcd.setCursor(0, row);
  lcd.print("                ");
}

// ==================================================
// SETUP
// ==================================================

void setup() {
  // Siapkan level OFF sebelum pin beralih ke output (relay aktif LOW).
  gpio_set_level((gpio_num_t)RELAY1_PIN, HIGH);
  gpio_set_level((gpio_num_t)RELAY2_PIN, HIGH);

  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);

  setRelay1(false);
  setRelay2(false);

  Serial.begin(115200);
  mulaiWifi();
  delay(1000);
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
      catatan.println("{\"ina219_ok\":false,\"relay_command\":\"OFF\",\"relay2_on\":false}");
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