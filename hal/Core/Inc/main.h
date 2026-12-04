/**
 ******************************************************************************
 * @file    main.h
 * @brief   Definisi pin & konfigurasi peripheral untuk board Black Pill F401.
 *
 * Pinout final (bebas konflik, sesuai blueprint HardwareEng):
 *   PA0..PA7 : LED[0..7]  (8 LED utama, satu port berurutan)
 *   PB0      : POT_1      (ADC1_IN8)
 *   PB1      : KY-037 AO  (ADC1_IN9, sensor suara / VU meter)
 *   PB13     : BTN_2      (EXTI13, falling edge, pull-up)
 *   PB10     : BTN_1      (sweep on/off)
 *   PB14     : BTN_3      (toggle mode POT; long-press 2s = VU meter)
 *   PB12     : LED_MODE   (indikator mode; mati=speed, nyala=brightness, kedip=VU)
 ******************************************************************************
 */

#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

/* ---- 8 LED utama ---- */
#define LED_PORT                GPIOA
#define LED_PIN_START           0u
#define LED_COUNT               8u
#define LED_ALL_MASK            0xFFu

/* ---- LED_MODE (indikator mode potensiometer) ---- */
#define LED_MODE_PORT           GPIOB
#define LED_MODE_PIN            GPIO_PIN_12

/* ---- Tombol ---- */
#define BTN1_PORT               GPIOB   /* BTN_1: sweep on/off      */
#define BTN1_PIN                GPIO_PIN_10
#define BTN2_PORT               GPIOB   /* BTN_2: EXTI13 override   */
#define BTN2_PIN                GPIO_PIN_13
#define BTN2_EXTI_IRQn          EXTI15_10_IRQn
#define BTN3_PORT               GPIOB   /* BTN_3: toggle POT mode   */
#define BTN3_PIN                GPIO_PIN_14

/* ---- Potensiometer (ADC) ---- */
#define POT_ADC                 ADC1
#define POT_ADC_CHANNEL         ADC_CHANNEL_8  /* PB0 = ADC1_IN8 */

/* ---- KY-037 (sensor suara / VU meter) ---- */
#define KY_PIN                  GPIO_PIN_1     /* PB1 = ADC1_IN9 (AO) */
#define KY_ADC_CHANNEL          ADC_CHANNEL_9

/* ---- PWM LED (TIM update interrupt) ---- */
#define PWM_TIM                 TIM3
#define PWM_TIM_IRQn            TIM3_IRQn
#define PWM_TIM_CLK_HZ          84000000u   /* APB1 timer clock 84 MHz */
#define PWM_UPDATE_HZ          25000u      /* 25 kHz ISR */
#define PWM_STEPS              100u        /* 100 langkah = 250 Hz refresh */
#define PWM_PSC                0u          /* tanpa prescale */
#define PWM_ARR                ((PWM_TIM_CLK_HZ / PWM_UPDATE_HZ) - 1u)  /* 3359 */

/* ---- Timing (HAL_GetTick, ms) ---- */
#define DEBOUNCE_MS             40u
#define EXTI_OVERRIDE_MS        5000u
#define BTN2_LONG_PRESS_MS      4000u   /* tahan BTN_2 -> on/off (STOP) */
#define SWEEP_DELAY_MIN_MS      50u
#define SWEEP_DELAY_MAX_MS      1000u

/* ---- VU meter (KY-037) ---- */
#define LONG_PRESS_MS           2000u   /* tahan BTN_3 untuk toggle VU */
#define VU_SAMPLE_MS            2u      /* periode sampling envelope   */
#define VU_NOISE_FLOOR          90u     /* baseline ADC saat hening    */
#define VU_PEAK_DECAY           4u      /* penurunan peak per sample   */
#define VU_LEVELS               8u      /* jumlah LED (level 0..8)     */
#define VU_LED_BLINK_MS         250u    /* kedip LED_MODE saat VU      */
/* Threshold level (log/doubling, unit = amplitude di atas noise floor):
 *  >=  4 -> 1 LED, >=8 ->2, >=16 ->3, >=32 ->4, >=64 ->5,
 *  >=128 ->6, >=256 ->7, >=512 ->8.   (kalibrasi: atur array di app_core.c) */

void Error_Handler(void);
void SystemClock_Config(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
