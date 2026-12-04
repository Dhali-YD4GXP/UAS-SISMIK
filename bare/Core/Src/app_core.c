/**
 ******************************************************************************
 * @file    app_core.c
 * @brief   Implementasi BARE-METAL (register langsung, tanpa HAL).
 *
 * Pinout (blueprint final):
 *   PA0..PA7 : LED[0..7] (output, satu port)
 *   PB0      : POT_1 (ADC1_IN8)
 *   PB1      : BTN_2 (EXTI1, falling, pull-up)
 *   PB10     : BTN_1 (sweep toggle, pull-up)
 *   PB14     : BTN_3 (mode toggle, pull-up)
 *   PB12     : LED_MODE (indikator)
 *
 * Basis waktu: SysTick 1 ms. PWM: TIM3 update interrupt 10 kHz (100 langkah).
 ******************************************************************************
 */

#include "app_core.h"
#include "stm32f401xe.h"

/* ============================ Pin ========================================= */
#define LED_PORT       GPIOA
#define LED_PIN_START  0u
#define LED_ALL_MASK   0xFFu

#define LED_MODE_PORT  GPIOB
#define LED_MODE_PIN   12u

#define BTN1_PIN       10u   /* BTN_1 sweep on/off */
#define BTN2_PIN       13u   /* BTN_2 EXTI13       */
#define BTN3_PIN       14u   /* BTN_3 mode toggle  */

#define POT_ADC_CH     8u    /* PB0 = ADC1_IN8 */
#define KY_ADC_CH      9u    /* PB1 = ADC1_IN9 (KY-037 AO) */

#define PWM_PSC        0u                              /* tanpa prescale */
#define PWM_ARR        ((84000000u / 25000u) - 1u)      /* 3359 -> 25 kHz */

#define DEBOUNCE_MS        40u
#define EXTI_OVERRIDE_MS   5000u
#define BTN2_LONG_PRESS_MS 4000u
#define SWEEP_DELAY_MIN_MS 50u
#define SWEEP_DELAY_MAX_MS 1000u

#define LONG_PRESS_MS      2000u
#define VU_SAMPLE_MS       2u
#define VU_NOISE_FLOOR     90u
#define VU_PEAK_DECAY      4u
#define VU_LEVELS          8u
#define VU_LED_BLINK_MS    250u

/* ============================ Telemetry =================================== */
volatile uint16_t g_adc_raw        = 0u;
volatile uint8_t  g_pot_mode       = 0u;
volatile uint8_t  g_brightness_pct = 100u;
volatile uint16_t g_sweep_delay_ms = 200u;
volatile uint8_t  g_led_pattern    = 0x01u;
volatile uint8_t  g_mode_led_state = 0u;
volatile uint8_t  g_vu_mode        = 0u;
volatile uint8_t  g_vu_level       = 0u;
volatile uint16_t g_vu_peak        = 0u;
volatile uint16_t g_vu_raw         = 0u;
volatile uint8_t  g_power_state    = 1u;

/* ============================ State ======================================= */
static volatile uint32_t s_tick_ms = 0u;

static volatile uint8_t  s_exti_flag       = 0u;
static volatile uint32_t s_exti_start      = 0u;
static uint8_t           s_exti_active     = 0u;

static uint8_t           s_sweep_enabled   = 0u;
static uint32_t          s_sweep_last      = 0u;

static volatile uint8_t  s_pwm_step        = 0u;

static uint8_t  s_btn1_state = 0u, s_btn1_last = 0u;
static uint32_t s_btn1_deb   = 0u;
static uint8_t  s_btn3_state = 0u, s_btn3_last = 0u;
static uint32_t s_btn3_deb   = 0u;
static uint32_t s_btn3_press_start = 0u;
static uint8_t  s_btn3_long_fired  = 0u;

static uint8_t  s_btn2_state       = 0u;
static uint8_t  s_btn2_last        = 0u;
static uint32_t s_btn2_deb         = 0u;
static uint32_t s_btn2_press_start = 0u;
static uint8_t  s_btn2_long_fired  = 0u;

static volatile uint16_t s_vu_peak  = 0u;
static uint32_t s_vu_last           = 0u;
static uint32_t s_mode_blink_tick   = 0u;
static uint8_t  s_mode_blink_on     = 0u;

/* ============================ Helper ====================================== */
uint32_t App_GetTickMs(void)
{
    return s_tick_ms;
}

static uint32_t Map(uint32_t x, uint32_t in_min, uint32_t in_max,
                    uint32_t out_min, uint32_t out_max)
{
    if (x <= in_min) return out_min;
    if (x >= in_max) return out_max;
    return out_min + ((x - in_min) * (out_max - out_min)) / (in_max - in_min);
}

static uint8_t DebounceRead(GPIO_TypeDef *port, uint16_t pin,
                            uint8_t *state, uint8_t *last, uint32_t *deb)
{
    uint8_t raw = ((port->IDR & (1u << pin)) == 0u) ? 1u : 0u; /* active-low */
    if (raw != *last) {
        *last = raw;
        *deb  = s_tick_ms;
    }
    if ((s_tick_ms - *deb) >= DEBOUNCE_MS) {
        if (raw != *state) {
            *state = raw;
            return raw;
        }
    }
    return 0u;
}

/* ============================ Init ======================================== */
void App_Init(void)
{
    g_pot_mode       = 0u;
    g_brightness_pct = 100u;
    g_sweep_delay_ms = 200u;
    g_led_pattern    = 0x01u;
    g_mode_led_state = 0u;
    g_adc_raw        = 0u;

    g_vu_mode        = 0u;
    g_vu_level       = 0u;
    g_vu_peak        = 0u;
    g_vu_raw         = 0u;

    s_sweep_enabled = 0u;
    s_exti_active   = 0u;
    s_exti_flag     = 0u;
    s_pwm_step      = 0u;
    s_vu_peak       = 0u;

    /* ADC1 start continuous */
    ADC1->CR2 |= ADC_CR2_CONT | ADC_CR2_ADON;
    ADC1->CR2 |= ADC_CR2_SWSTART;

    /* TIM3 base, update interrupt */
    TIM3->PSC = PWM_PSC;
    TIM3->ARR = PWM_ARR;
    TIM3->DIER |= TIM_DIER_UIE;
    TIM3->CR1 |= TIM_CR1_CEN;

    App_UpdateMainLedOutput();
    App_UpdateModeIndicatorLed();
}

/* ============================ ADC / POT =================================== */
static void App_SelectAdcChannel(uint8_t ch)
{
    ADC1->CR2 &= ~ADC_CR2_ADON;      /* berhenti sejenak */
    ADC1->SQR3 = ch;
    ADC1->CR2 |= ADC_CR2_CONT | ADC_CR2_ADON;
    ADC1->CR2 |= ADC_CR2_SWSTART;
}

void App_ReadPotentiometer(void)
{
    if (g_vu_mode) {
        return;   /* saat VU, ADC dipakai KY-037 */
    }

    /* Clear overrun agar konversi kontinyu tidak macet. */
    if (ADC1->SR & ADC_SR_OVR) {
        ADC1->SR &= ~ADC_SR_OVR;
    }

    uint16_t raw = (uint16_t)(ADC1->DR & 0x0FFFu);

    /* Low-pass filter (EMA). */
    g_adc_raw = (uint16_t)(g_adc_raw - (g_adc_raw >> 4) + (raw >> 4));

    if (g_pot_mode == 0u) {
        g_sweep_delay_ms = (uint16_t)Map(g_adc_raw, 0u, 4095u,
                                         SWEEP_DELAY_MIN_MS, SWEEP_DELAY_MAX_MS);
    } else {
        g_brightness_pct = (uint8_t)Map(g_adc_raw, 0u, 4095u, 0u, 100u);
    }
}

/* ============================ Button 1 ==================================== */
void App_HandleButton1_SweepControl(void)
{
    if (DebounceRead(GPIOB, BTN1_PIN, &s_btn1_state, &s_btn1_last, &s_btn1_deb)) {
        s_sweep_enabled = (uint8_t)(!s_sweep_enabled);
    }
}

/* ============================ Button 3 ==================================== */
void App_HandleButton3_ModeSwitch(void)
{
    uint32_t now = s_tick_ms;
    uint8_t raw  = ((GPIOB->IDR & (1u << BTN3_PIN)) == 0u) ? 1u : 0u;

    if (raw != s_btn3_last) {
        s_btn3_last = raw;
        s_btn3_deb  = now;
    }
    if ((now - s_btn3_deb) < DEBOUNCE_MS) {
        return;
    }

    if (raw == s_btn3_state) {
        if (raw == 1u && !s_btn3_long_fired &&
            (now - s_btn3_press_start) >= LONG_PRESS_MS) {
            s_btn3_long_fired = 1u;
            App_ToggleVumeterMode();
        }
        return;
    }

    s_btn3_state = raw;
    if (raw == 1u) {
        s_btn3_press_start = now;
        s_btn3_long_fired  = 0u;
    } else if (!s_btn3_long_fired) {
        g_pot_mode = (uint8_t)(!g_pot_mode);
        App_UpdateModeIndicatorLed();
    }
}

/* ============================ VU Meter (KY-037) =========================== */
void App_ToggleVumeterMode(void)
{
    g_vu_mode = (uint8_t)(!g_vu_mode);
    if (g_vu_mode) {
        s_vu_peak  = 0u;
        g_vu_level = 0u;
        App_SelectAdcChannel(KY_ADC_CH);
    } else {
        App_SelectAdcChannel(POT_ADC_CH);
    }
    App_UpdateModeIndicatorLed();
    App_UpdateMainLedOutput();
}

/* Petakan amplitude puncak -> level LED (0..8) secara log/doubling. */
static uint8_t VU_LevelFromPeak(uint16_t peak)
{
    static const uint16_t thr[VU_LEVELS] = { 4u, 8u, 16u, 32u,
                                             64u, 128u, 256u, 512u };
    uint8_t lvl = 0u;
    for (uint8_t i = 0u; i < VU_LEVELS; i++) {
        if (peak >= thr[i]) {
            lvl = (uint8_t)(i + 1u);
        }
    }
    return lvl;
}

void App_ProcessVumeter(void)
{
    if (!g_vu_mode) {
        return;
    }

    if ((s_tick_ms - s_vu_last) < VU_SAMPLE_MS) {
        return;
    }
    s_vu_last = s_tick_ms;

    if (ADC1->SR & ADC_SR_OVR) {
        ADC1->SR &= ~ADC_SR_OVR;
    }
    uint16_t raw = (uint16_t)(ADC1->DR & 0x0FFFu);
    g_vu_raw = raw;

    /* Sinyal unipolar: amplitude = deviasi di atas noise floor (diam ~85). */
    uint16_t amp = (raw > VU_NOISE_FLOOR) ? (uint16_t)(raw - VU_NOISE_FLOOR) : 0u;

    /* Peak-hold + decay. */
    if (amp > s_vu_peak) {
        s_vu_peak = amp;
    } else if (s_vu_peak >= VU_PEAK_DECAY) {
        s_vu_peak -= VU_PEAK_DECAY;
    } else {
        s_vu_peak = 0u;
    }

    g_vu_peak  = s_vu_peak;
    g_vu_level = VU_LevelFromPeak(s_vu_peak);
}

/* ============================ LED Mode ==================================== */
void App_UpdateModeIndicatorLed(void)
{
    if (g_vu_mode) {
        if ((s_tick_ms - s_mode_blink_tick) >= VU_LED_BLINK_MS) {
            s_mode_blink_tick = s_tick_ms;
            s_mode_blink_on   = (uint8_t)(!s_mode_blink_on);
        }
        g_mode_led_state = s_mode_blink_on;
    } else {
        g_mode_led_state = g_pot_mode;
    }
    if (g_mode_led_state) {
        LED_MODE_PORT->BSRR = (1u << LED_MODE_PIN);
    } else {
        LED_MODE_PORT->BSRR = (1u << (LED_MODE_PIN + 16u));
    }
}

/* ============================ Sweep ======================================= */
void App_SweepLedLeft(void)
{
    if (!s_sweep_enabled || g_vu_mode) return;
    if ((s_tick_ms - s_sweep_last) < g_sweep_delay_ms) return;
    s_sweep_last = s_tick_ms;

    if (g_led_pattern == 0x80u) {
        g_led_pattern = 0x01u;
    } else {
        g_led_pattern <<= 1u;
    }
}

/* ============================ Power (On/Off via STOP) ===================== */
/* Tahan BTN_2 >= 4 detik -> STOP (off). Tekan BTN_2 saat off -> bangun. */
static void App_EnterStopMode(void)
{
    g_power_state = 0u;

    LED_MODE_PORT->BSRR = (1u << (LED_MODE_PIN + 16u));
    LED_PORT->BSRR      = ((uint32_t)LED_ALL_MASK << (LED_PIN_START + 16u));

    TIM3->CR1 &= ~TIM_CR1_CEN;
    ADC1->CR2 &= ~ADC_CR2_ADON;

    SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
    PWR->CR  &= ~PWR_CR_PDDS;     /* stop, bukan standby */
    PWR->CR  &= ~PWR_CR_LPDS;     /* regulator utama on  */
    __WFI();
    SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;

    /* bangun: pulihkan clock, restart ADC & TIM */
    SystemClock_Config();
    ADC1->CR2 |= ADC_CR2_CONT | ADC_CR2_ADON;
    ADC1->CR2 |= ADC_CR2_SWSTART;
    TIM3->CR1 |= TIM_CR1_CEN;

    s_exti_flag        = 0u;
    s_exti_active      = 0u;
    s_btn2_state       = 1u;
    s_btn2_last        = 1u;
    s_btn2_long_fired  = 1u;
    s_btn2_press_start = s_tick_ms;

    g_power_state = 1u;
    App_UpdateMainLedOutput();
    App_UpdateModeIndicatorLed();
}

void App_HandleButton2_PowerControl(void)
{
    uint32_t now = s_tick_ms;
    uint8_t raw  = ((GPIOB->IDR & (1u << BTN2_PIN)) == 0u) ? 1u : 0u;

    if (raw != s_btn2_last) {
        s_btn2_last = raw;
        s_btn2_deb  = now;
    }
    if ((now - s_btn2_deb) < DEBOUNCE_MS) {
        return;
    }

    if (raw == s_btn2_state) {
        if (raw == 1u && !s_btn2_long_fired &&
            (now - s_btn2_press_start) >= BTN2_LONG_PRESS_MS) {
            s_btn2_long_fired = 1u;
            App_EnterStopMode();
        }
        return;
    }

    s_btn2_state = raw;
    if (raw == 1u) {
        s_btn2_press_start = now;
        s_btn2_long_fired  = 0u;
    }
}

/* ============================ EXTI Override =============================== */
void App_HandleInterruptOverride(void)
{
    if (s_exti_flag) {
        s_exti_flag   = 0u;
        s_exti_active = 1u;
        s_exti_start  = s_tick_ms;
    }
    if (s_exti_active && (s_tick_ms - s_exti_start) >= EXTI_OVERRIDE_MS) {
        s_exti_active = 0u;
    }
}

/* ============================ Output LED ================================== */
void App_UpdateMainLedOutput(void)
{
    uint8_t pattern;
    uint8_t brightness;

    if (s_exti_active) {
        pattern    = LED_ALL_MASK;
        brightness = 100u;
    } else if (g_vu_mode) {
        uint8_t lvl = g_vu_level;
        pattern = (lvl >= VU_LEVELS) ? LED_ALL_MASK : (uint8_t)((1u << lvl) - 1u);
        brightness = 100u;
    } else if (g_pot_mode == 1u) {
        pattern    = LED_ALL_MASK;
        brightness = g_brightness_pct;
    } else {
        pattern    = g_led_pattern;
        brightness = g_brightness_pct;
    }

    uint8_t on  = (s_pwm_step < brightness) ? pattern : 0u;
    uint8_t off = (uint8_t)(~on & LED_ALL_MASK);

    uint32_t bsrr = ((uint32_t)off << (LED_PIN_START + 16u)) |
                    ((uint32_t)on  << LED_PIN_START);
    LED_PORT->BSRR = bsrr;
}

/* ============================ ISR ========================================= */
void App_EXTI_ISR(void)
{
    if (EXTI->PR & EXTI_PR_PR13) {
        EXTI->PR = EXTI_PR_PR13;
        s_exti_flag = 1u;
    }
}

void App_TIM3_ISR(void)
{
    if (TIM3->SR & TIM_SR_UIF) {
        TIM3->SR = (uint32_t)(~TIM_SR_UIF);
        s_pwm_step++;
        if (s_pwm_step >= 100u) {
            s_pwm_step = 0u;
        }
        App_UpdateMainLedOutput();
    }
}

void App_SysTick_ISR(void)
{
    s_tick_ms++;
}
