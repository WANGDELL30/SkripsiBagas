# Dashboard lokal penyiraman ESP32

Aplikasi Flask ini memantau JSON Lines dari ESP32, menyimpan riwayat di SQLite, menampilkan grafik tanpa CDN, membuat peringatan diagnostik, menerima penanda cuaca manual, dan mengekspor CSV. Server sengaja hanya bind ke `127.0.0.1`. Tidak ada login, cloud, kendali relay, atau pengiriman perintah ke ESP32.

## Yang tersedia

- Mode **DEMO** dengan label jelas dan database `data/demo.sqlite3`.
- Mode **hardware** dengan database terpisah `data/eksperimen.sqlite3`.
- Pemilih COM port dari browser atau opsi `--port COMx`.
- Kartu soil, ADC, perintah relay, V/I/P, koneksi ESP32, dan INA219.
- Grafik 15 menit, 1 jam, dan 24 jam yang dibatasi/diperkecil menjadi maksimal 900 titik.
- Kejadian info/peringatan/error, ekspor CSV, dan penanda cuaca manual.
- Data lama otomatis tidak ditampilkan sebagai data langsung setelah 5 detik tanpa sampel valid.

## Instalasi Windows

Prasyarat: Python 3.10 atau lebih baru.

```powershell
cd "C:\File Kerjaan\File kerjaan bagas\dashboard_penyiraman"
py -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -r requirements.txt
```

Jika PowerShell memblokir aktivasi, jalankan langsung `.\.venv\Scripts\python.exe app.py --mode demo`.

## Menjalankan DEMO

```powershell
python app.py --mode demo
```

Buka <http://127.0.0.1:5000>. Data simulasi dibuat setiap sekitar satu detik. CSV mode ini bernama `simulasi_demo.csv` dan **bukan data eksperimen**.

Alternatif: klik dua kali `mulai_demo.bat` setelah environment dibuat.

## Menjalankan dengan ESP32

**Alat dua relay dengan BH1750 (27 November).** Buka `../sketch_nov27a/sketch_nov27a.ino` di Arduino IDE. Sketch ini menggunakan library BH1750 (Christopher Laws), LiquidCrystal_I2C dan Adafruit INA219. Pilih board dan port ESP32 yang sesuai lalu Upload. Jika sketch sudah terbuka sejak sebelum pembaruan, buka kembali versi dari disk dan pastikan ada fungsi `kirimDashboard()`. Pada alat ini R1 mengendalikan pompa dengan ambang 80% dan R2 memiliki jeda mati 60 detik. Otomatisasi mulai setelah pembacaan tanah pertama.

Tutup Serial Monitor/Plotter, jalankan `mulai_hardware.bat`, buka http://127.0.0.1:5000 dan pilih COM alat. Periksa label HARDWARE dan waktu pembaruan. Kartu **Intensitas cahaya** menampilkan rata-rata baru setiap sekitar 4 detik (20 pembacaan × 200 ms). Sorot sensor dengan senter selama 5–10 detik, lalu tutup selama 5–10 detik. Periksa perubahan lux di kartu dan kolom `light_lux` pada ekspor CSV. Jika status sensor gagal, cek alamat modul terhadap `0x23` dalam sketch, serta SDA GPIO21 dan SCL GPIO22. Setelah memperbaiki sambungan, restart ESP32 untuk mengulang inisialisasi.

**Alat satu relay dengan kalibrasi Preferences.** Ikuti langkah berikut untuk versi awal.

1. Upload `firmware/penyiraman_dashboard.ino` melalui Arduino IDE. Library yang dipakai sama dengan sketch awal: `hd44780` dan `Adafruit INA219`.
2. Lakukan kalibrasi melalui Serial Monitor bila perlu (`DRY`, `WET`, `VOFF`, `ISCALE`, `ARM`). Nilai tetap disimpan di Preferences ESP32.
3. **Tutup Arduino Serial Monitor**. Satu COM port tidak boleh dibuka dashboard dan Serial Monitor bersamaan.
4. Jalankan:

   ```powershell
   python app.py --mode hardware
   ```

5. Buka <http://127.0.0.1:5000>, klik **Muat ulang**, pilih COM port, lalu **Hubungkan**.

Port juga dapat ditentukan saat start:

```powershell
python app.py --mode hardware --port COM5
```

Alternatif: `mulai_hardware.bat`. Backend hanya membaca serial; ia tidak menulis `ARM`, `STOP`, atau perintah lain.

## Konfigurasi peringatan

Edit `config.json`, lalu restart aplikasi. Nilai awal berikut **bukan batas universal** dan wajib disesuaikan dari pengukuran sistem:

- `near_zero_current_a`: arus yang dianggap hampir nol saat ON;
- `on_zero_current_delay_seconds`: jeda untuk menghindari alarm saat start;
- `off_current_warning_a`: arus signifikan saat perintah OFF;
- `pump_voltage_min_v` dan `pump_voltage_max_v`: batas hanya saat relay diperintahkan ON;
- `stale_after_seconds`: keterlambatan sampel sebelum data dianggap tidak langsung.

Contoh pengguna sekitar `0,8 V` terjadi tanpa konteks status relay. Dashboard tidak memperingatkan tegangan rendah ketika relay OFF/null. INA219 yang berada setelah relay juga tidak dapat dianggap mengukur baterai terus-menerus saat relay OFF.

`soil_calibration.adc_dry/wet` boleh tetap `null` karena firmware baru mengirim nilai aktual Preferences di setiap sampel. Isi fallback ini hanya jika firmware tidak mengirim kedua field tersebut. Jangan menyalin angka ilustrasi dokumentasi.

## Ekspor dan cuaca

Pilih kondisi cuaca dan tulis catatan, lalu klik **Simpan penanda cuaca**. Ini adalah input manusia, bukan hasil sensor. Tombol **Ekspor CSV** mengunduh sampel dari database mode yang sedang berjalan dan memasangkan penanda cuaca terakhir yang berlaku pada waktu sampel.

## Pengujian

```powershell
python -m unittest discover -s tests -v
```

Tes mencakup parser JSON/non-JSON, nilai arus negatif kecil, schema salah, aturan peringatan utama, penyimpanan SQLite, pemisahan mode, endpoint DEMO, dan ekspor CSV. Uji hardware fisik tetap memerlukan ESP32 dan tidak dapat dibuktikan hanya dari komputer.

## Catatan keselamatan dan batas diagnosis

- Website tidak bisa menentukan kabel fisik mana yang lepas; semua pesan kabel adalah indikasi berdasarkan gejala.
- `relay_command: "ON"` hanya membuktikan perintah firmware, bukan bahwa kontak relay benar-benar tertutup.
- Tegangan baterai, PLTS, dan superkapasitor ditampilkan sebagai “belum ada sensor” sampai ada jalur ukur terpisah.
- Sekering, rating relay, catu 12 V, dan pemisahan daya ESP32 tetap harus ditangani pada perangkat keras.

Detail schema ada di `PANDUAN_DATA_ESP_WEBSITE.md`.

