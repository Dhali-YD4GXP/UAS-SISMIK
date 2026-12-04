/**
 ******************************************************************************
 * @file    app_core.h
 * @brief   Deklarasi fungsi modular & variabel telemetry (non-static, volatile)
 *          untuk dibaca real-time oleh STM32CubeMonitor via SWD.
 ******************************************************************************
 */

#ifndef __APP_CORE_H
#define __APP_CORE_H

#include <stdint.h>

/* ============================ Telemetry (Global) ========================== */
/* Semua variabel di bawah wajib global + volatile agar terbaca CubeMonitor.  */
extern volatile uint16_t g_adc_raw;          /* nilai mentah ADC 0..4095      */
extern volatile uint8_t  g_pot_mode;         /* 0 = Speed, 1 = Brightness     */
extern volatile uint8_t  g_brightness_pct;   /* 0..100                        */
extern volatile uint16_t g_sweep_delay_ms;   /* 50..1000 ms                   */
extern volatile uint8_t  g_led_pattern;      /* bitmask LED utama 0..7        */
extern volatile uint8_t  g_mode_led_state;   /* 0 mati, 1 nyala (LED_MODE)   */
extern volatile uint8_t  g_vu_mode;          /* 0 normal, 1 VU meter          */
extern volatile uint8_t  g_vu_level;         /* 0..8 LED menyala (VU)         */
extern volatile uint16_t g_vu_peak;          /* amplitude puncak (VU)         */
extern volatile uint16_t g_vu_raw;           /* ADC mentah KY-037 0..4095    */
extern volatile uint8_t  g_power_state;      /* 1 on, 0 off (STOP)           */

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

/* Callback dari ISR (bukan HAL_Delay; hanya set flag) */
void App_EXTI_Button2_ISR(void);
void App_PWM_Tick_ISR(void);

#endif /* __APP_CORE_H */
