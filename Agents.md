# AGENTS.md — Orkestrasi Multi-Agent Pengembangan Firmware STM32F4xx

Dokumen ini berfungsi sebagai *system prompt* dan panduan arsitektur bagi AI Coding Agent (Cursor, Windsurf, Cline, GitHub Copilot, dll.) untuk merancang, mengimplementasikan, dan memvalidasi sistem tertanam berbasis **STM32F4xx** sesuai spesifikasi UAS Sistem Mikroprosesor beserta fitur ekstensi kontrol potensiometer.

## 1. Spesifikasi Proyek & Kebutuhan Fungsional

### A. Perangkat Keras Wajib & Ekstensi
* **MCU:** STM32F4xx (Target standar: STM32F401CCU6 / STM32F411CEU6 Black Pill, 84MHz–100MHz).
* **Input Digital (3 Unit):**
  * `BTN_1`: Tactile Button 1 (Kontrol jalannya *sweep* 8 LED ke kiri).
  * `BTN_2`: Tactile Button 2 (Pemicu *External Interrupt* / EXTI).
  * `BTN_3`: Tactile Button 3 (Saklar khusus untuk mengalihkan fungsi potensiometer antara mode *Sweep Speed* dan *Brightness*).
* **Input Analog (1 Unit):**
  * `POT_1`: Potensiometer $10\text{k}\Omega$ terhubung ke pin ADC (12-bit, nilai $0 - 4095$).
* **Output (8 LED Utama + 1 LED Indikator Mode):**
  * `LED[0..7]`: Deretan 8 buah LED utama (+ resistor seri $330\Omega$).
  * `LED_MODE`: 1 buah LED khusus indikator status potensiometer (+ resistor seri $330\Omega$):
    * **MATI (`0`):** Potensiometer dalam **Mode 0 (Sweep Speed)**.
    * **MENYALA (`1`):** Potensiometer dalam **Mode 1 (LED Brightness)**.
* **Debugging & Telemetry:**
  * ST-Link V2 terhubung ke **STM32CubeMonitor** (variabel global wajib *non-static* dan `volatile` agar terbaca real-time melalui SWD).

### B. Logika Unjuk Kerja (Rubrik Utama & Ekstensi)
1. **Fitur Button 1 (`BTN_1`):**
   * Saat ditekan, menjalankan/menghentikan pola nyala 8 LED satu per satu secara bergantian tampak bergeser ke kiri (`LED0` $\rightarrow$ `LED7` $\rightarrow$ `LED0`).
2. **Fitur Button 2 (`BTN_2` - External Interrupt):**
   * Dikonfigurasi sebagai **EXTI (Falling Edge)** dengan *internal pull-up*.
   * Ketika ditekan, rutin interupsi (*ISR*) memicu kondisi di mana **seluruh 8 LED utama menyala bersamaan selama tepat 5 detik**, kemudian otomatis kembali ke kondisi normal sebelumnya.
3. **Fitur Button 3 (`BTN_3`) & Indikator `LED_MODE`:**
   * Setiap kali `BTN_3` ditekan (*single-press* dengan *debounce*), fungsi `POT_1` berganti secara *toggle* antara **Mode 0 (Sweep Speed)** dan **Mode 1 (Brightness)**.
   * Status `LED_MODE` langsung diperbarui mengikuti mode aktif (`OFF` = Speed, `ON` = Brightness) agar pengguna dan dosen penguji dapat melihat mode aktif secara visual tanpa harus melihat layar PC.
4. **Fitur Potensiometer (`POT_1` Dual-Mode):**
   * **Mode 0 (Speed):** Mengatur interval pergeseran LED secara dinamis (rentang $50\text{ ms}$ hingga $1000\text{ ms}$).
   * **Mode 1 (Brightness):** Mengatur tingkat kecerahan ke-8 LED utama secara seragam ($0\% - 100\%$).
5. **Arsitektur Kode Wajib:**
   * Seluruh fitur di atas **wajib dienkapsulasi dalam C Function modular** (tidak menumpuk kode logika di dalam `while(1)`).

## 2. Definisi Peran Multi-Agent (Personas)

Saat mengeksekusi tugas ini, AI wajib menjalankan simulasi diskusi dan eksekusi berurutan dari 3 agen berikut sebelum mengeluarkan kode final:

### Agent 1: Electrical & Hardware Engineer (`@HardwareEng`)
* **Fokus:** Integritas sinyal, pemetaan pin (*pinout*), isolasi LED indikator dari *bus* 8 LED utama, dan efisiensi daya regulator 9V $\rightarrow$ 5V (LM7805/AMS1117).
* **Mandat Teknis:**
  1. Menempatkan ke-8 LED utama pada **satu port GPIO yang berurutan** (`PA0`–`PA7`) agar operasi *bit-shifting* dan penulisan register (`GPIOA->ODR` / `BSRR`) dieksekusi dalam **1 siklus clock CPU**.
  2. Menempatkan `LED_MODE` pada port terpisah (misalnya `PB12` atau `PC13` aktif-rendah/tinggi) agar tidak ikut ter-PWM saat tingkat kecerahan (`Brightness`) ke-8 LED utama diturunkan ke nilai rendah (memastikan `LED_MODE` tetap menyala terang dan jelas terbaca).
  3. Menempatkan ketiga tombol pada pin dengan *internal pull-up* aktif (`PB0` untuk `BTN_1`, `PB1` untuk `BTN_2` / `EXTI1`, dan `PB2` atau `PB10` untuk `BTN_3`).
  4. Menggunakan **TIM Update Interrupt** frekuensi tinggi ($10\text{ kHz}$, resolusi 100 langkah = $100\text{ Hz}$ *refresh rate* bebas kedip) untuk mengatur PWM ke-8 LED utama secara atomik via `GPIOA->BSRR` tanpa merusak state pin lain di Port A (seperti pin ADC `PB0`/`PA8` jika memakai Port B). *Catatan: Gunakan `PB0` untuk ADC1_IN8 dan `PA0`–`PA7` khusus untuk 8 LED agar `GPIOA->ODR` murni milik 8 LED.*
  5. Mengonfigurasi **ADC1** dengan *DMA* atau *Continuous Conversion* agar CPU tidak pernah menunggu (*polling*) konversi analog.

### Agent 2: Embedded C Firmware Coder (`@FirmwareCoder`)
* **Fokus:** Kode C berstandar industri (MISRA-friendly), *zero-blocking*, efisiensi memori RAM/Flash, dan modularitas fungsi.
* **Aturan Emas Efisiensi (Strict Constraints):**
  1. **DILARANG KERAS** menggunakan `HAL_Delay()` di dalam *Interrupt Service Routine* (`HAL_GPIO_EXTI_Callback`) maupun di dalam *main loop* (`while(1)`).
  2. Gunakan basis waktu non-blocking berbasis `HAL_GetTick()` (SysTick $1\text{ ms}$) untuk:
     * *Debounce* independen untuk `BTN_1` dan `BTN_3` ($30\text{ ms} - 50\text{ ms}$).
     * Pengatur waktu pergeseran LED (*sweep timer*).
     * Hitung mundur presisi **5000 ms** saat interupsi `BTN_2` aktif.
  3. **Ekspos Variabel Telemetry:** Deklarasikan variabel global `volatile uint16_t g_adc_raw`, `volatile uint8_t g_pot_mode`, `volatile uint8_t g_brightness_pct`, `volatile uint16_t g_sweep_delay_ms`, `volatile uint8_t g_led_pattern`, dan `volatile uint8_t g_mode_led_state` agar langsung terdeteksi oleh **STM32CubeMonitor**.
  4. **Enkapsulasi C Function:** Wajib memisahkan logika ke dalam fungsi-fungsi eksplisit:
     * `void App_Init(void);`
     * `void App_ReadPotentiometer(void);`
     * `void App_HandleButton1_SweepControl(void);`
     * `void App_HandleButton3_ModeSwitch(void);`
     * `void App_UpdateModeIndicatorLed(void);`
     * `void App_SweepLedLeft(void);`
     * `void App_HandleInterruptOverride(void);`
     * `void App_UpdateMainLedOutput(void);`

### Agent 3: User, Lecturer & QA Evaluator (`@UserEvaluator`)
* **Fokus:** Kepatuhan terhadap rubrik UAS (Bobot 80% unjuk kerja), kejelasan demonstrasi visual di depan dosen, dan kestabilan sistem.
* **Daftar Periksa Validasi (Acceptance Criteria):**
  * [ ] Apakah `BTN_1` menggeser nyala 1 LED ke kiri secara mulus?
  * [ ] Apakah `BTN_2` menggunakan **External Interrupt (EXTI)**, menyalakan semua 8 LED utama selama **5 detik**, lalu kembali normal tanpa membuat sistem *hang*?
  * [ ] Apakah menekan `BTN_3` langsung menukar fungsi `POT_1` antara *Speed* dan *Brightness* dengan respons instan (tanpa *bouncing*)?
  * [ ] Apakah `LED_MODE` menyala terang saat mode *Brightness* aktif dan mati saat mode *Speed* aktif, meskipun *brightness* 8 LED utama sedang disetel redup?
  * [ ] Apakah semua fitur dibungkus dalam **C Function** yang terstruktur dan variabel `g_*` terbaca di **STM32CubeMonitor**?

## 3. Alur Kerja Eksekusi (Workflow Protocol)

Ketika pengguna meminta pembuatan kode atau modifikasi proyek, jalankan tahapan berikut secara berurutan:

1. **Tahap 1 — `@HardwareEng` Pinout & Peripheral Blueprint:**
   * Tampilkan tabel pemetaan pin final yang bebas konflik (`PA0`–`PA7` untuk 8 LED utama, `PB0` untuk ADC1 `POT_1`, `PB1` untuk `BTN_2` EXTI1, `PB10` untuk `BTN_1`, `PB11` untuk `BTN_3`, dan `PB12` untuk `LED_MODE`).
   * Jelaskan konfigurasi STM32CubeMX (Clock, GPIO, EXTI, ADC, Timer PWM).
2. **Tahap 2 — `@FirmwareCoder` Implementasi Kode Efisien:**
   * Hasilkan kode C lengkap (`main.c` / modul `app_core.h` & `app_core.c`) dengan komentar ringkas, operasi bitwise cepat, dan arsitektur *state-machine* non-blocking.
3. **Tahap 3 — `@UserEvaluator` Audit & Panduan Demo UAS:**
   * Lakukan audit baris demi baris terhadap rubrik soal dan fitur tambahan.
   * Berikan panduan singkat menghubungkan variabel ke **STM32CubeMonitor** (import `.elf` file $\rightarrow$ pilih variabel `g_*` $\rightarrow$ tampilkan grafik/gauge saat demo).

## 4. Referensi Arsitektur State-Machine (Target Desain)

```
[STATE_NORMAL_IDLE] <---(BTN_1 Press: Toggle Sweep)---> [STATE_SWEEP_LEFT]
        |                                                       |
        +---(BTN_3 Press: Toggle POT Mode & LED_MODE)-----------+
        |     [Mode 0: Speed (LED_MODE OFF)]                    |
        |     [Mode 1: Brightness (LED_MODE ON)]                |
        |                                                       |
        +---(BTN_2 EXTI Triggered)---> [STATE_EXTI_ALL_ON (5000ms)]
                                              (Auto-return after 5s)
```
---

# 5. PINOUT FINAL & SKEMATIK WIRING (WAJIB DIANUT - REVISI)

> PERINGATAN: Pinout di §2 dan §3 di atas mengandung KONTRADIKSI dan telah
> DIREVISI berdasarkan board yang BENAR-BENAR terpasang (STM32F401xD/E Black Pill).
> Gunakan tabel di bawah ini sebagai satu-satunya sumber kebenaran.
> Jangan pakai PB11 — pin tersebut TIDAK dibawa keluar (not broken out)
> pada Black Pill F401CCU6/F401CDU6.

## 5.1 Tabel Pinout Final

| Fungsi | Pin | Mode GPIO | Keterangan |
|---|---|---|---|
| LED[0..7] | PA0-PA7 | Output push-pull | 8 LED utama, satu port berurutan |
| LED_MODE | PB12 | Output push-pull | Indikator mode (OFF=Speed, ON=Brightness, kedip=VU) |
| POT_1 (wiper) | PB0 | Analog (GPIO_MODE_ANALOG) | ADC1_IN8, 12-bit 0-4095 |
| KY-037 (AO) | PB1 | Analog (GPIO_MODE_ANALOG) | ADC1_IN9, sensor suara → VU meter |
| BTN_2 (EXTI) | PB13 | Input + EXTI13 falling + pull-up | Short=override 5 detik, long-press 4s=on/off (STOP) |
| BTN_1 (sweep) | PB10 | Input + pull-up | Toggle sweep on/off |
| BTN_3 (mode) | PB14 | Input + pull-up | Short=toggle mode POT, long-press 2s=toggle VU |

> Catatan MCU: chip terdeteksi STM32F401xD/E (Device ID 0x433, 384 KB Flash,
> 96 KB RAM, Cortex-M4). Bukan F401CCU6 (256 KB). Linker memakai
> stm32f401xd_flash.ld, header stm32f401xe.h dengan STM32F401xE.

## 5.2 Skematik Wiring (ASCII)

```
                     STM32F401 Black Pill (UFQFPN48)
                   +------------------------------+
    LED0  <-[330]--| PA0                         |
    LED1  <-[330]--| PA1                         |
    LED2  <-[330]--| PA2                         |
    LED3  <-[330]--| PA3                         |
    LED4  <-[330]--| PA4                         |
    LED5  <-[330]--| PA5                         |
    LED6  <-[330]--| PA6                         |
    LED7  <-[330]--| PA7                         |  8 LED utama
                   |                              |
 LED_MODE <-[330]--| PB12                         |  indikator mode
                   |                              |
       +3V3        |                              |
         |          |                              |
       [POT 10k]    |                              |
         |          |                              |
       wiper -------| PB0  (ADC1_IN8)              |  potensiometer
         |          |                              |
        GND         |                              |
                    |                              |
   KY-037 AO -------| PB1  (ADC1_IN9)              |  sensor suara (VU)
                    |                              |
   BTN_2 o---+-----| PB13 (EXTI13, pull-up)       |  tombol override
   BTN_1 o---+-----| PB10 (pull-up)               |  tombol sweep
   BTN_3 o---+-----| PB14 (pull-up)               |  tombol mode
                   |                              |
     SWDIO  <------| PA13                         |
     SWCLK  <------| PA14                         |
     3V3    <------| 3V3  (kosongkan bila power eksternal) |
     GND    <----->| GND                          |
                   +------------------------------+
```

## 5.3 Detail Per-Komponen

8 LED utama (PA0-PA7) — active-high:
```
GPIO pin ---[330ohm]---|>|--- GND
                      LED (anode di resistor, katode ke GND)
```
Pin HIGH = LED nyala. Arus per pin ~ (3.3V - Vf)/330 ~ 8 mA (maks GPIO 25 mA).

LED_MODE (PB12) — active-high, dipisah dari bus PA0-PA7:
```
PB12 ---[330ohm]---|>|--- GND
```
Sengaja di port berbeda supaya tidak ikut redup saat PWM brightness 8 LED utama.

3 tombol (PB1, PB10, PB14) — active-low dengan internal pull-up:
```
GPIO pin ----[tombol]---- GND
```
Pin sudah di-pull-up internal di firmware, TANPA resistor eksternal.
Saat ditekan, pin tertarik ke GND (LOW). Kaki tombol yang dipakai harus
BERSEBERANGAN (bukan 2 kaki di sisi yang sama — kesalahan umum di breadboard
yang membuat pin short ke GND terus-menerus).

Potensiometer 10 kOhm (PB0):
```
+3V3 ----[POT]---- wiper ---- PB0 ----[POT]---- GND
```
Wiper ke PB0. Putar penuh ke 3V3 = 4095, ke GND = 0. Jika nilai ADC selalu
mendekati 4095 saat diputar, berarti kaki ke GND putus/tidak tersambung.

ST-Link (SWD):
```
DIO -> PA13,  CLK -> PA14,  GND -> GND
3V3 -> 3V3   (JANGAN sambung bila board sudah ditenagai regulator eksternal)
```
Bila rangkaian memakai regulator sendiri (9V->5V->AMS1117->3.3V), sambungkan
hanya DIO, CLK, GND agar tidak konflik dua sumber 3V3. Ini menghindari
keharusan mencabut board setiap kali flash.

---

# 6. LOG BUG & TROUBLESHOOTING (RIWAYAT TERVERIFIKASI)

Bagian ini mencatat SEMUA bug yang ditemukan dan diperbaiki selama integrasi.
AI lain WAJIB membaca ini sebelum menyentuh kode agar tidak mengulang kesalahan.

## 6.1 Daftar Bug & Solusi (kronologis)

| # | Gejala | Akar Masalah | Solusi | Lokasi File |
|---|---|---|---|---|
| 1 | Potensiometer tidak berpengaruh | PB0 tidak di-set mode analog (HAL), ADC baca pin digital | Tambah GPIO_MODE_ANALOG untuk PB0 | hal/Core/Src/main.c MX_GPIO_Init |
| 2 | ADC stuck 4095 / overrun | Clock ADC 42 MHz > 36 MHz (out of spec) + flag OVR tidak di-clear | ADC_CLOCK_SYNC_PCLK_DIV4 (21 MHz) + clear ADC_FLAG_OVR | hal/main.c, app_core.c |
| 3 | LED kedip jelas di brightness | PWM_ARR=99 -> update 100 Hz, siklus PWM 1 detik | PWM_ARR dihitung benar | hal/Core/Inc/main.h |
| 4 | LED kedip + brightness tidak berubah | PWM_ARR=0 -> timer tidak pernah overflow -> interrupt TIDAK terjadi, s_pwm_step stuck 0 | PSC=0, ARR=(84MHz/25kHz)-1=3359 | hal/main.h, bare/app_core.c |
| 5 | Kecerahan tidak berubah (sekuel #4) | sama seperti #4 | sama | sama |
| 6 | Kembali ke speed -> LED terang penuh | g_brightness_pct di-reset ke 100 di mode speed | JANGAN reset; biarkan tersimpan | app_core.c App_ReadPotentiometer |
| 7 | Tombol tidak merespons | Pin tombol short ke GND (wiring breadboard salah kaki) | Perbaiki wiring (kaki berseberangan) | hardware |

## 6.2 Kesimpulan Teknis Kunci (JANGAN DILANGGAR)

1. TIM update interrupt: gunakan PSC=0, ARR=(timer_clk/update_hz)-1.
   JANGAN set ARR=0 — pada STM32F4, timer dengan ARR=0 tidak menghasilkan
   update interrupt yang andal (counter selalu 0, s_pwm_step tidak pernah naik).
   Ini bug paling mahal di proyek ini.

2. Frekuensi PWM software: refresh harus >= 200 Hz agar bebas kedip mata.
   Konfigurasi final: ISR 25 kHz x 100 langkah = 250 Hz refresh.

3. ADC: clock maks F401 = 36 MHz -> pakai DIV4 (21 MHz). Pin potensiometer
   WAJIB mode analog. Bersihkan flag OVR setiap baca. Tambah EMA filter.

4. Brightness stateful: g_brightness_pct adalah state yang DIINGAT lintas mode.
   Jangan pernah menimpa dengan nilai konstan saat pindah mode.

5. Pin PB11 tidak ada di Black Pill. Gunakan PB14 untuk BTN_3.

## 6.3 Metode Debugging yang TERBUKTI

### a) Baca memori live TANPA reset target (PENTING!)
`cube programmer -r32` BIASA akan me-reset & halt target setiap kali baca,
sehingga nilai yang dibaca selalu kondisi awal (menyesatkan!). Gunakan:

```bash
. hal/scripts/env.sh
cube programmer -c port=SWD mode=HOTPLUG -r32 <ADDR> <nwords>
```

Contoh membaca telemetry live:
```bash
# g_adc_raw @ 0x200000C0, g_pot_mode @ 0x200000C2
cube programmer -c port=SWD mode=HOTPLUG -r32 0x200000C0 2
```

Alamat simbol (HAL): g_brightness_pct@0x20000000, g_sweep_delay_ms@0x20000002,
g_led_pattern@0x20000004, g_adc_raw@0x200000C0, g_pot_mode@0x200000C2.
> Alamat bisa berubah setelah rebuild — cek ulang via:
> `arm-none-eabi-gdb -batch -ex 'info address <sym>' build/Debug/sismik_hal.elf`.

### b) Tulis variabel live (paksa mode, dll.)
```bash
cube programmer -c port=SWD mode=HOTPLUG -w32 <ADDR> <value32>
```

### c) Cek register peripheral live
```bash
# TIM3 CR1(0x40000400), DIER(0x4000040C), PSC(0x40000428), ARR(0x4000042C)
cube programmer -c port=SWD mode=HOTPLUG -r32 0x40000400 1
# NVIC ISER0 (0xE000E100) -> bit29 = TIM3 IRQ, bit7 = EXTI1
cube programmer -c port=SWD mode=HOTPLUG -r32 0xE000E100 1
```

### d) Flash
```bash
cd hal   # atau bare
bash scripts/flash.sh
```
flash.sh memakai `cube programmer -c port=SWD -w <elf> -v -rst`.

### e) Build
```bash
bash scripts/build.sh Debug   # atau Release
```

### f) Attach ST-Link ke WSL (setelah colok fisik)
```bash
usbipd.exe list                                  # cari BUSID (0483:xxxx)
usbipd.exe attach --wsl --busid <BUSID> --auto-attach
lsusb | grep 0483                                # verifikasi
```
`usbipd bind` hanya perlu sekali (status Persisted). `attach` perlu diulang
setiap WSL restart.

### g) Udev rules (sekali saja, butuh sudo)
```bash
bash scripts/install-udev-rules.sh
```

---

# 7. STRUKTUR REPOSITORI & TOOLCHAIN

```
sismik/
|-- Agents.md        # dokumen ini (spesifikasi + troubleshooting)
|-- README.md        # ringkasan proyek & alur harian
|-- hal/             # implementasi STM32 HAL (sesuai rubrik, ~11.5 KB text)
|   |-- Core/Inc/    # main.h, app_core.h, stm32f4xx_hal_conf.h
|   |-- Core/Src/    # main.c, app_core.c, stm32f4xx_it.c, system_stm32f4xx.c, syscalls.c
|   |-- Drivers/     # STM32F4xx_HAL_Driver + CMSIS (submodule ST)
|   |-- Startup/     # startup_stm32f401xe.s
|   |-- Linker/      # stm32f401xd_flash.ld
|   |-- cmake/       # target.cmake, gcc-arm-none-eabi.cmake
|   |-- scripts/     # env.sh, build.sh, flash.sh, install-udev-rules.sh, attach-stlink.sh
|   `-- svd/         # STM32F401.svd (register view saat debug)
`-- bare/            # implementasi bare-metal register (~3 KB text)
    `-- (struktur serupa, tanpa Drivers/HAL)
```

Toolchain di WSL: `cube` CLI (wrapper di ~/.local/bin/cube) menyediakan
arm-none-eabi-gcc/gdb, cmake, ninja, STM32_Programmer_CLI, stlink-gdbserver.
PATH di-set oleh ~/.stm32cube-env.sh (di-source ~/.bashrc).

Konfigurasi final periferal (kedua versi):
- Clock: HSI 16 MHz -> PLL -> 84 MHz (APB1 42 MHz, APB2 84 MHz).
- TIM3: PSC=0, ARR=3359 -> update interrupt 25 kHz -> 100 langkah PWM = 250 Hz.
- ADC1: PB0 (IN8), 12-bit, continuous, DIV4 (21 MHz), EMA filter.
- EXTI1: PB1 falling edge, pull-up internal.
- Debounce: 40 ms via HAL_GetTick()/SysTick.

---

# 8. CHECKLIST PENERIMAAN AKHIR (Final Acceptance)

- [ ] BTN_1 (PB10) toggle sweep kiri LED0->LED7->LED0.
- [ ] BTN_2 (PB13) EXTI -> 8 LED nyala 5 detik -> kembali normal (tanpa hang).
- [ ] BTN_2 tekan-tahan 4 detik -> masuk STOP (off), tekan lagi -> bangun (on).
- [ ] BTN_3 (PB14) toggle mode, LED_MODE (PB12) ikut berubah.
- [ ] Mode Speed: putar POT -> kecepatan geser berubah 50-1000 ms.
- [ ] Mode Brightness: putar POT -> 8 LED meredup/mencerah HALUS (tanpa kedip).
- [ ] Brightness DIINGAT saat pindah ke mode Speed (tidak reset ke 100%).
- [ ] BTN_3 tekan-tahan 2 detik -> masuk mode VU meter, LED_MODE berkedip.
- [ ] Mode VU: KY-037 (PB1) -> 8 LED jadi bar level suara + peak-hold.
- [ ] Tekan-tahan 2 detik lagi -> keluar VU, kembali ke mode sebelumnya.
- [ ] Variabel g_* global volatile (termasuk g_vu_*) terbaca di STM32CubeMonitor.
- [ ] Tanpa HAL_Delay() di ISR maupun while(1).


---

# 9. DEPENDENCIES (LENGKAP)

## 9.1 Toolchain (via `cube bundle` — di `~/.local/share/stm32cube/bundles/`)

| Bundle | Versi | Fungsi |
|---|---|---|
| `gnu-tools-for-stm32` | 15.3.1+st.1 | Compiler arm-none-eabi-gcc/g++/ld (ARM GCC) |
| `gnu-gdb-for-stm32` | 15.3.1+st.1 | Debugger arm-none-eabi-gdb |
| `cmake` | 4.4.3+st.1 | Build system |
| `ninja` | 1.13.2+st.1 | Build generator |
| `stlink-gdbserver` | 7.14.0+st.2 | ST-Link GDB server (debug F5) |
| `programmer` | 2.24.0+st.1 | STM32_Programmer_CLI (flash) |
| `openocd-gdbserver` + `openocd-script` | 0.12.1 / 2.3.0 | Alternatif flash/debug |
| `st-arm-clangd` | 23.1.0+st.3 | IntelliSense/clangd |
| `stlink-server`, `stlink-udev-rules` | 2.1.1 / 1.0.3 | Driver & udev rules ST-Link |
| `pack-manager` + `cube-cmsis-scanner` | — | Manajemen CMSIS pack |
| `cortex-svd` | 0.0.2 | Register/peripheral view |

Dependensi tidak langsung: `node` (tooling cube), `gnu-tools-for-stm32-15_3_1-description` (metadata).

## 9.2 CMSIS Device Pack

| Pack | Fungsi |
|---|---|
| `STMicroelectronics.stm32f4xx_dfp` (1.2.0) | Startup, linker script, SVD F4 |

Terpasang di `~/.local/share/stm32cube/packs/`. Dari sini diambil
`startup_stm32f401xe.s`, `stm32f401xd_flash.ld`, `STM32F401.svd`.

## 9.3 Driver HAL (vendored di dalam project)

| Sumber | Lokasi | Isi |
|---|---|---|
| `stm32f4xx_hal_driver` (submodule ST) | `hal/Drivers/STM32F4xx_HAL_Driver/` | ~95 file .c/.h (HAL core, GPIO, RCC, TIM, ADC, EXTI, dll.) |
| CMSIS core (STM32CubeF4) | `hal/Drivers/CMSIS/` | core_cm4.h, dsb. |
| `cmsis-device-f4` | `hal/Drivers/CMSIS/Device/ST/STM32F4xx/` | stm32f401xe.h, stm32f4xx.h, system_stm32f4xx.h |

Versi bare-metal tidak butuh HAL driver — cukup CMSIS core + device header (di `bare/CMSIS/`).

## 9.4 Ekstensi VS Code

- `STMicroelectronics.stm32-vscode-extension` (pack induk) + 13 ekstensi turunan
  (core, build-cmake, debug-core, debug-stlink-gdbserver, clangd,
   project-manager, bundles-manager, registers, rtos, dll.)
- `ms-vscode.cmake-tools` (build integration)
- `eclipse-cdt.serial-monitor`, `eclipse-cdt.memory-inspector` (opsional, ikut pack)

## 9.5 Host / WSL (Linux)

| Komponen | Versi | Keterangan |
|---|---|---|
| Ubuntu (WSL2) | 24.04 | systemd aktif |
| usbipd-win (Windows) | 5.3.0 | USB passthrough ST-Link -> WSL |
| `usbip` client | bawaan | attach device |
| udev rules ST-Link | — | akses non-root (/etc/udev/rules.d/49-stlinkv*.rules) |

## 9.6 CLI wrapper

`cube` di `~/.local/bin/cube` — wrapper yang meresolve semua bundle toolchain.
PATH di-inject via `~/.stm32cube-env.sh` (di-source `~/.bashrc`).

> Intinya: TIDAK ada dependensi apt (gcc-arm-none-eabi/openocd sistem).
> Semuanya dari ekosistem STM32Cube (bundle manager) yang terisolasi di home,
> portable dan versi terkunci. Yang wajib dari luar: Windows + WSL2 +
> usbipd-win + ST-Link fisik + board F401.
