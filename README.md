# Firmware STM32F4 — Proyek UAS Sistem Mikroprosesor

Dua implementasi dari spesifikasi di `Agents.md` (sweep 8 LED, EXTI, ADC
potensiometer dual-mode). Target: **STM32F401xD/E** Black Pill (384 KB Flash).

```
sismik/
├── hal/     # Implementasi STM32 HAL (sesuai Agents.md, HAL_GetTick non-blocking)
└── bare/    # Implementasi bare-metal register (tanpa HAL, SysTick manual)
```

## Pinout (final, bebas konflik)

| Fungsi | Pin | Catatan |
|---|---|---|
| LED[0..7] | PA0–PA7 | 8 LED utama, satu port berurutan |
| POT_1 | PB0 | ADC1_IN8, 12-bit 0–4095 |
| KY-037 (AO) | PB1 | ADC1_IN9, sensor suara → VU meter |
| BTN_2 (EXTI) | PB13 | falling edge, pull-up internal |
| BTN_1 (sweep) | PB10 | pull-up |
| BTN_3 (mode) | PB14 | pull-up |
| LED_MODE | PB12 | mati=speed, nyala=brightness, kedip=VU |

## Fitur

- **BTN_1**: toggle sweep 8 LED geser kiri (LED0→LED7→LED0).
- **BTN_2**: EXTI13 (falling) → semua 8 LED nyala tepat 5 detik → kembali normal.
  Tekan-tahan 4 detik = on/off system (STOP mode), tekan lagi untuk bangun.
- **BTN_3**: toggle mode potensiometer (debounce 40 ms).
  - Mode 0 = Sweep Speed (POT memetakan 50–1000 ms).
  - Mode 1 = Brightness (POT memetakan 0–100%, PWM software 100 langkah @250 Hz).
  - Tekan-tahan 2 detik = toggle **VU meter** (KY-037).
- **VU meter (KY-037)**: 8 LED jadi bar level suara + peak-hold.
  - Sinyal AO KY-037 di ADC1_IN9 (unipolar, diam ≈ 0.07 V). Amplitude =
    deviasi di atas `VU_NOISE_FLOOR`, di-peak-hold dengan decay, lalu
    dipetakan ke level 0–8 secara logaritmik (threshold doubling) agar
    responsif di suara pelan.
  - LED_MODE berkedip saat mode VU aktif.
- **LED_MODE**: menyala hanya saat mode Brightness (kedip saat VU).
- Timing non-blocking; **tanpa** `HAL_Delay()` di ISR/loop utama.
- Variabel telemetry global `volatile` untuk STM32CubeMonitor:
  `g_adc_raw`, `g_pot_mode`, `g_brightness_pct`, `g_sweep_delay_ms`,
  `g_led_pattern`, `g_mode_led_state`, `g_vu_mode`, `g_vu_level`,
  `g_vu_peak`, `g_vu_raw`, `g_power_state`.

## Arsitektur PWM (software, tanpa mengganggu pin lain)

TIM3 update interrupt 10 kHz (PSC/ARR → 100 langkah = 100 Hz refresh).
Tiap ISR: `on = (step < g_brightness_pct) ? pattern : 0`, lalu tulis **atomik**
via `GPIOA->BSRR` (bit 0–7 untuk set, bit 16–23 untuk reset) sehingga LED_MODE
(PB12) dan pin lain tidak terpengaruh.

## Build & Flash

Buka folder `hal/` atau `bare/` di VS Code, lalu:

- `Ctrl+Shift+B` → Build (Debug)
- Task **Build + Flash** → build lalu flash via ST-Link
- `F5` → debug (ST-Link GDB, register/SVD)

Dari terminal:

```bash
cd hal            # atau bare
bash scripts/build.sh Debug
bash scripts/flash.sh
```

Toolchain ST (`cube`, `arm-none-eabi-gcc`, `cmake`, `ninja`) sudah ada di PATH
via `~/.stm32cube-env.sh` (di-source `~/.bashrc`).

## Perbedaan HAL vs Bare-metal

| Aspek | hal/ | bare/ |
|---|---|---|
| Driver | STM32Cube HAL (`USE_HAL_DRIVER`) | CMSIS register langsung |
| Tick | `HAL_GetTick()` (SysTick 1 ms) | SysTick manual (`s_tick_ms`) |
| EXTI | `HAL_GPIO_EXTI_Callback` | `App_EXTI1_ISR` (register) |
| TIM PWM | `HAL_TIM_PeriodElapsedCallback` | `App_TIM3_ISR` (register) |
| ADC | `HAL_ADC` continuous | `ADC1->DR` continuous |
| Ukuran | ~11 KB text | ~2.9 KB text |
| Cocok untuk | Sesuai rubrik (dosen minta HAL) | Hemat flash, latihan register |

## Catatan hardware

Chip terdeteksi: **STM32F401xD/E**, ID `0x433`, 384 KB Flash, 96 KB RAM.
Jika board Anda berbeda varian, sesuaikan `CMSIS_Dname` di `cmake/target.cmake`,
`STM32F4xx` di `CMakeLists.txt`, serta `deviceName` di `.vscode/launch.json`.
