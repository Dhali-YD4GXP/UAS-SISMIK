/**
 ******************************************************************************
 * @file    app_core.h
 * @brief   Deklarasi fungsi modular & variabel telemetry (non-static, volatile).
 *          Versi BARE-METAL (tanpa HAL) — timing via SysTick.
 ******************************************************************************
 */

#ifndef __APP_CORE_H
#define __APP_CORE_H

#include <stdint.h>

/* ============================ Telemetry (Global) ========================== */
extern volatile uint16_t g_adc_raw;
extern volatile uint8_t  g_pot_mode;
extern volatile uint8_t  g_brightness_pct;
extern volatile uint16_t g_sweep_delay_ms;
extern volatile uint8_t  g_led_pattern;
extern volatile uint8_t  g_mode_led_state;
extern volatile uint8_t  g_vu_mode;
extern volatile uint8_t  g_vu_level;
extern volatile uint16_t g_vu_peak;
extern volatile uint16_t g_vu_raw;
extern volatile uint8_t  g_power_state;

/* ============================ API Modular ================================= */
void App_Init(void);
void App_ReadPotentiometer(void);
void App_HandleButton1_SweepControl(void);
void App_HandleButton3_ModeSwitch(void);
void App_HandleButton2_PowerControl(void);
void App_UpdateModeIndicatorLed(void);
void App_SweepLedLeft(void);
void App_HandleInterruptOverride(void);
void App_UpdateMainLedOutput(void);
void App_ProcessVumeter(void);
void App_ToggleVumeterMode(void);

/* ISR hooks (dipanggil dari vector table handler) */
void App_EXTI_ISR(void);
void App_TIM3_ISR(void);
void App_SysTick_ISR(void);

/* Waktu saat ini dalam ms (diinkremen SysTick). */
uint32_t App_GetTickMs(void);

/* Pulihkan clock setelah bangun dari STOP (didefinisikan di main.c). */
void SystemClock_Config(void);

#endif /* __APP_CORE_H */
