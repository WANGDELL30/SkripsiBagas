# Kontrak data ESP32 → website

Dashboard membaca serial **115200 baud** dengan format **JSON Lines**: satu objek JSON lengkap di satu baris, diakhiri `\n`. Log boot atau teks debugging boleh tetap ada karena backend mengabaikan baris yang tidak diawali `{`. Baris yang terlihat seperti JSON tetapi schema-nya salah dicatat sebagai kejadian parsing.

## Schema sampel

Sketch dua relay `../sketch_nov27a/sketch_nov27a.ino` juga mengirim `light_lux` (rata-rata BH1750 dalam lux, ≥0), `bh1750_ok` (true ketika tersedia, false saat gagal, null selama menunggu rata-rata pertama) dan `relay2_on` (boolean). Ketika pembacaan gagal atau belum lengkap, `light_lux` bernilai null. Nol berarti terukur 0 lx. Sampel lama tanpa field ini tetap diterima. R1 dilaporkan sebagai `relay_command`, arus INA219 dikonversi dari mA ke A, dan daya dari mW ke W. Penanda cuaca tetap diisi manual.

```json
{
  "soil_percent": 78.4,
  "soil_adc": 2478,
  "relay_command": "ON",
  "pump_voltage_v": 12.08,
  "pump_current_a": 0.421,
  "pump_power_w": 5.086,
  "ina219_ok": true,
  "soil_ok": true,
  "soil_adc_dry": 3100,
  "soil_adc_wet": 1600,
  "automation_armed": true
}
```

Angka `3100`, `1600`, dan angka pengukuran di atas hanya ilustrasi format—**bukan kalibrasi perangkat pengguna**. Sketch yang disertakan mengirim nilai `dry` dan `wet` aktual dari `Preferences`.

| Field | Jenis | Arti |
|---|---|---|
| `soil_percent` | number/null | Hasil rumus kalibrasi firmware, 0–100%. |
| `soil_adc` | integer/null | ADC mentah GPIO34. |
| `relay_command` | `"ON"`/`"OFF"`/null | Perintah aktual keluaran firmware ke relay. Bukan bukti kontak fisik relay. |
| `pump_voltage_v` | number/null | Tegangan bus sisi pompa (VIN−) setelah `koreksiVolt`. |
| `pump_current_a` | number/null | Arus setelah `faktorArus`; nilai negatif kecil boleh terjadi karena offset. |
| `pump_power_w` | number/null | `pump_voltage_v × pump_current_a`. |
| `ina219_ok` | boolean/null | Hasil status inisialisasi/pembacaan INA219. |
| `soil_ok` | boolean/null | `false` bila kalibrasi soil belum valid atau firmware mendeteksi kegagalan. |
| `soil_adc_dry` | integer/null | Nilai `dry` aktual dari Preferences. |
| `soil_adc_wet` | integer/null | Nilai `wet` aktual dari Preferences. |
| `automation_armed` | boolean/null | Status `arm` firmware. Website tidak boleh mengubahnya. |

Gunakan `null`, bukan `0`, untuk nilai yang belum ada. Nol adalah hasil ukur yang sah. Backend memberi stempel waktu berdasarkan jam laptop di zona `Asia/Jakarta`; jam ESP32 tidak dijadikan waktu eksperimen.

## Data sementara yang diberikan

Data `0,788–0,800 V`, sekitar `-0,001–0,000 A`, dan `-0,00 W` diterima parser. Arus negatif sangat kecil tidak otomatis dianggap kerusakan. Karena contoh awal tidak menyertakan soil, perintah relay, nilai kalibrasi, atau status init, representasi amannya memakai `null` untuk field tersebut; lihat `firmware/contoh_data.jsonl`.

## Perubahan pada sketch

`firmware/penyiraman_dashboard.ino` adalah salinan sketch awal dengan tambahan fungsi `kirimJson...`. Hal berikut dipertahankan:

- GPIO34 soil, GPIO26 relay, SDA21/SCL22;
- relay aktif-low;
- ON bila `<79%`, OFF bila `>=80%`, dan hysteresis pada 79–<80%;
- rumus `100 * (adc-adcKering) / (adcBasah-adcKering)`;
- `Preferences` namespace `hybrid12v` dan key `dry`, `wet`, `voff`, `iscale`, `arm`;
- `setCalibration_32V_2A()`, koreksi tegangan, faktor arus, LCD, dan perintah serial lama.

Tambahan JSON tidak menerima perintah dari website. Untuk kalibrasi dengan Serial Monitor, hentikan dashboard hardware dahulu agar COM port tidak dibuka dua aplikasi.

