/**
 ******************************************************************************
 * @file    app_core.c
 * @brief   Implementasi modular fitur: sweep LED, EXTI override, ADC POT,
 *          mode speed/brightness, dan software PWM via TIM update interrupt.
 *
 * Semua timing non-blocking memakai HAL_GetTick() (SysTick 1 ms).
 * TIDAK ADA HAL_Delay() di ISR maupun main loop.
 ******************************************************************************
 */

#include "app_core.h"
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim3;
extern void SystemClock_Config(void);

/* ============================ Telemetry (Global) ========================== */
volatile uint16_t g_adc_raw        = 0u;   /* ADC mentah 0..4095            */
volatile uint8_t  g_pot_mode       = 0u;   /* 0 = Speed, 1 = Brightness     */
volatile uint8_t  g_brightness_pct = 100u; /* 0..100                        */
volatile uint16_t g_sweep_delay_ms = 200u; /* 50..1000                      */
volatile uint8_t  g_led_pattern    = 0x01u;/* bitmask LED 0..7              */
volatile uint8_t  g_mode_led_state = 0u;   /* LED_MODE mati/nyala           */
volatile uint8_t  g_vu_mode        = 0u;   /* 0 normal, 1 VU meter          */
volatile uint8_t  g_vu_level       = 0u;   /* 0..8 LED menyala (VU)         */
volatile uint16_t g_vu_peak        = 0u;   /* amplitude puncak              */
volatile uint16_t g_vu_raw         = 0u;   /* ADC mentah KY-037             */
volatile uint8_t  g_power_state    = 1u;   /* 1 = on, 0 = off (STOP)        */

/* ============================ State Internal ============================== */
static volatile uint8_t  s_exti_flag       = 0u;   /* set oleh ISR BTN_2    */
static volatile uint32_t s_exti_start_tick = 0u;
static uint8_t           s_exti_active     = 0u;

static uint8_t           s_sweep_enabled   = 0u;   /* BTN_1 toggle          */
static uint32_t          s_sweep_last_tick = 0u;

static volatile uint8_t  s_pwm_step        = 0u;   /* 0..99, diupdate ISR   */

static uint8_t           s_btn1_state      = 0u;
static uint8_t           s_btn1_last       = 0u;
static uint32_t          s_btn1_deb_tick   = 0u;
static uint8_t           s_btn3_state      = 0u;
static uint8_t           s_btn3_last       = 0u;
static uint32_t          s_btn3_deb_tick   = 0u;
static uint32_t          s_btn3_press_start= 0u;
static uint8_t           s_btn3_long_fired = 0u;

static uint8_t           s_btn2_state      = 0u;
static uint8_t           s_btn2_last       = 0u;
static uint32_t          s_btn2_deb_tick   = 0u;
static uint32_t          s_btn2_press_start= 0u;
static uint8_t           s_btn2_long_fired = 0u;

static volatile uint16_t s_vu_peak         = 0u;
static uint32_t          s_vu_last_tick    = 0u;
static uint32_t          s_mode_blink_tick = 0u;
static uint8_t           s_mode_blink_on   = 0u;

/* ============================ Helper ====================================== */
static uint8_t DebounceRead(GPIO_TypeDef *port, uint16_t pin,
                            uint8_t *state, uint8_t *last, uint32_t *tick)
{
    uint8_t raw = (HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_RESET) ? 1u : 0u;
    if (raw != *last) {
        *last = raw;
        *tick = HAL_GetTick();
    }
    if ((HAL_GetTick() - *tick) >= DEBOUNCE_MS) {
        if (raw != *state) {
            *state = raw;
            return raw;              /* transisi stabil baru terjadi */
        }
    }
    return 0u;                       /* tidak ada aksi / bukan rising */
}

static uint32_t Map(uint32_t x, uint32_t in_min, uint32_t in_max,
                    uint32_t out_min, uint32_t out_max)
{
    if (x <= in_min) {
        return out_min;
    }
    if (x >= in_max) {
        return out_max;
    }
    return out_min + ((x - in_min) * (out_max - out_min)) / (in_max - in_min);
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

    HAL_ADC_Start(&hadc1);
    HAL_TIM_Base_Start_IT(&htim3);

    App_UpdateMainLedOutput();
    App_UpdateModeIndicatorLed();
}

/* ============================ ADC / POT =================================== */
/* Pindah channel ADC1 (IN8=POT, IN9=KY-037) hanya saat ganti mode.            */
static void App_SelectAdcChannel(uint32_t channel)
{
    ADC_ChannelConfTypeDef s = {0};
    s.Channel      = channel;
    s.Rank         = 1u;
    s.SamplingTime = ADC_SAMPLETIME_84CYCLES;

    HAL_ADC_Stop(&hadc1);
    HAL_ADC_ConfigChannel(&hadc1, &s);
    HAL_ADC_Start(&hadc1);
}

void App_ReadPotentiometer(void)
{
    if (g_vu_mode) {
        return;   /* saat VU, ADC dipakai KY-037 */
    }

    /* Continuous conversion: baca DR langsung, bersihkan overrun. */
    if (__HAL_ADC_GET_FLAG(&hadc1, ADC_FLAG_OVR)) {
        __HAL_ADC_CLEAR_FLAG(&hadc1, ADC_FLAG_OVR);
    }

    uint16_t raw = (uint16_t)HAL_ADC_GetValue(&hadc1);

    /* EMA ringan untuk meredam noise (alpha 1/16). */
    g_adc_raw = (uint16_t)((g_adc_raw * 15u + raw) / 16u);

    if (g_pot_mode == 0u) {
        /* Mode speed: POT mengatur kecepatan sweep. Brightness TIDAK diubah
           di sini agar nilai terakhir tetap tersimpan. */
        g_sweep_delay_ms = (uint16_t)Map(g_adc_raw, 0u, 4095u,
                                         SWEEP_DELAY_MIN_MS, SWEEP_DELAY_MAX_MS);
    } else {
        g_brightness_pct = (uint8_t)Map(g_adc_raw, 0u, 4095u, 0u, 100u);
    }
}

/* ============================ Button 1 (Sweep) ============================ */
void App_HandleButton1_SweepControl(void)
{
    if (DebounceRead(BTN1_PORT, BTN1_PIN,
                     &s_btn1_state, &s_btn1_last, &s_btn1_deb_tick)) {
        s_sweep_enabled = (uint8_t)(!s_sweep_enabled);
    }
}

/* ============================ Button 3 (Mode) ============================= */
void App_HandleButton3_ModeSwitch(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t raw  = (HAL_GPIO_ReadPin(BTN3_PORT, BTN3_PIN) == GPIO_PIN_RESET) ? 1u : 0u;

    if (raw != s_btn3_last) {
        s_btn3_last     = raw;
        s_btn3_deb_tick = now;
    }
    if ((now - s_btn3_deb_tick) < DEBOUNCE_MS) {
        return;   /* masih bouncing */
    }

    if (raw == s_btn3_state) {
        /* tombol stabil tertahan -> cek long-press 2 detik */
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
        /* short-press: toggle speed <-> brightness */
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
        App_SelectAdcChannel(KY_ADC_CHANNEL);
    } else {
        App_SelectAdcChannel(POT_ADC_CHANNEL);
    }
    App_UpdateModeIndicatorLed();
    App_UpdateMainLedOutput();
}

/* Petakan amplitude puncak -> level LED (0..8) secara log/doubling agar
   responsif di level rendah (bicara normal sudah terlihat). */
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

    uint32_t now = HAL_GetTick();
    if ((now - s_vu_last_tick) < VU_SAMPLE_MS) {
        return;
    }
    s_vu_last_tick = now;

    if (__HAL_ADC_GET_FLAG(&hadc1, ADC_FLAG_OVR)) {
        __HAL_ADC_CLEAR_FLAG(&hadc1, ADC_FLAG_OVR);
    }
    uint16_t raw = (uint16_t)HAL_ADC_GetValue(&hadc1);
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

/* ============================ LED Mode Indicator ========================== */
void App_UpdateModeIndicatorLed(void)
{
    if (g_vu_mode) {
        /* Mode VU: LED_MODE berkedip agar jelas berbeda dari brightness. */
        uint32_t now = HAL_GetTick();
        if ((now - s_mode_blink_tick) >= VU_LED_BLINK_MS) {
            s_mode_blink_tick = now;
            s_mode_blink_on   = (uint8_t)(!s_mode_blink_on);
        }
        g_mode_led_state = s_mode_blink_on;
    } else {
        g_mode_led_state = g_pot_mode;   /* 1 = brightness, 0 = speed */
    }
    HAL_GPIO_WritePin(LED_MODE_PORT, LED_MODE_PIN,
                      g_mode_led_state ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* ============================ Sweep LED kiri ============================== */
void App_SweepLedLeft(void)
{
    if (!s_sweep_enabled || g_vu_mode) {
        return;
    }
    if ((HAL_GetTick() - s_sweep_last_tick) < g_sweep_delay_ms) {
        return;
    }
    s_sweep_last_tick = HAL_GetTick();

    if (g_led_pattern == 0x80u) {
        g_led_pattern = 0x01u;       /* LED7 -> LED0 (wrap) */
    } else {
        g_led_pattern <<= 1u;        /* geser ke kiri */
    }
}

/* ============================ Power (On/Off via STOP) ===================== */
/* Tahan BTN_2 >= 4 detik -> masuk STOP (off). Tekan BTN_2 saat off -> bangun. */
static void App_EnterStopMode(void)
{
    g_power_state = 0u;

    /* Matikan semua LED agar sistem tampak off. */
    HAL_GPIO_WritePin(LED_MODE_PORT, LED_MODE_PIN, GPIO_PIN_RESET);
    LED_PORT->BSRR = ((uint32_t)LED_ALL_MASK << (LED_PIN_START + 16u));

    HAL_TIM_Base_Stop_IT(&htim3);
    HAL_ADC_Stop(&hadc1);
    HAL_SuspendTick();

    HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);

    /* ---- bangun (BTN_2 EXTI falling) ---- */
    SystemClock_Config();      /* pulihkan PLL 84 MHz */
    HAL_ResumeTick();

    HAL_ADC_Start(&hadc1);
    HAL_TIM_Base_Start_IT(&htim3);

    /* Sinkronkan state tombol & override agar tekanan wakeup tidak diproses. */
    s_exti_flag        = 0u;
    s_exti_active      = 0u;
    s_btn2_state       = 1u;
    s_btn2_last        = 1u;
    s_btn2_long_fired  = 1u;
    s_btn2_press_start = HAL_GetTick();

    g_power_state = 1u;
    App_UpdateMainLedOutput();
    App_UpdateModeIndicatorLed();
}

void App_HandleButton2_PowerControl(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t raw  = (HAL_GPIO_ReadPin(BTN2_PORT, BTN2_PIN) == GPIO_PIN_RESET) ? 1u : 0u;

    if (raw != s_btn2_last) {
        s_btn2_last     = raw;
        s_btn2_deb_tick = now;
    }
    if ((now - s_btn2_deb_tick) < DEBOUNCE_MS) {
        return;
    }

    if (raw == s_btn2_state) {
        /* tertahan stabil -> cek long-press 4 detik */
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
        s_exti_flag        = 0u;
        s_exti_active      = 1u;
        s_exti_start_tick  = HAL_GetTick();
    }
    if (s_exti_active &&
        (HAL_GetTick() - s_exti_start_tick) >= EXTI_OVERRIDE_MS) {
        s_exti_active = 0u;
    }
}

/* ============================ Output LED Utama ============================ */
void App_UpdateMainLedOutput(void)
{
    /* Pattern aktif:
     *  - EXTI override       : 8 LED menyala
     *  - VU meter            : bar LED sesuai level suara (peak-hold)
     *  - Mode brightness     : 8 LED menyala seragam
     *  - Mode speed (sweep)  : 1 LED sesuai pola geser
     */
    uint8_t pattern;
    uint8_t brightness;

    if (s_exti_active) {
        pattern    = LED_ALL_MASK;
        brightness = 100u;
    } else if (g_vu_mode) {
        uint8_t lvl = g_vu_level;
        pattern = (lvl >= VU_LEVELS) ? LED_ALL_MASK
                                     : (uint8_t)((1u << lvl) - 1u);
        brightness = 100u;   /* bar VU selalu terang penuh */
    } else if (g_pot_mode == 1u) {
        pattern    = LED_ALL_MASK;
        brightness = g_brightness_pct;
    } else {
        pattern    = g_led_pattern;
        brightness = g_brightness_pct;
    }

    uint8_t on = (s_pwm_step < brightness) ? pattern : 0u;
    uint8_t off = (uint8_t)(~on & LED_ALL_MASK);

    uint32_t bsrr = ((uint32_t)off << (LED_PIN_START + 16u)) |
                    ((uint32_t)on  << LED_PIN_START);
    LED_PORT->BSRR = bsrr;
}

/* ============================ ISR Callback ================================ */
/* Dipanggil dari stm32f4xx_it.c; TIDAK memakai HAL_Delay.                    */
void App_EXTI_Button2_ISR(void)
{
    s_exti_flag = 1u;
}

void App_PWM_Tick_ISR(void)
{
    s_pwm_step++;
    if (s_pwm_step >= PWM_STEPS) {
        s_pwm_step = 0u;
    }
    App_UpdateMainLedOutput();
}
