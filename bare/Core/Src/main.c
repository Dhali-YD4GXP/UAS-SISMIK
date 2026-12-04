/**
 ******************************************************************************
 * @file    main.c
 * @brief   BARE-METAL: init clock (HSI->84MHz), GPIO, EXTI, ADC, TIM, SysTick.
 ******************************************************************************
 */

#include "stm32f4xx.h"
#include "app_core.h"

#define POT_ADC_CH 8u   /* PB0 = ADC1_IN8 */
#define KY_ADC_CH  9u   /* PB1 = ADC1_IN9 */

static void Clock_Init(void);
static void GPIO_Init(void);
static void EXTI_Init(void);
static void ADC_Init(void);
static void TIM3_Init(void);
static void SysTick_Init(void);

int main(void)
{
    Clock_Init();
    SysTick_Init();
    GPIO_Init();
    EXTI_Init();
    ADC_Init();
    TIM3_Init();

    App_Init();

    while (1) {
        App_ReadPotentiometer();
        App_ProcessVumeter();
        App_HandleButton1_SweepControl();
        App_HandleButton3_ModeSwitch();
        App_HandleButton2_PowerControl();
        App_SweepLedLeft();
        App_HandleInterruptOverride();
        App_UpdateModeIndicatorLed();
        App_UpdateMainLedOutput();
    }
}

/* ============================ Clock: HSI 16 -> PLL 84 MHz ================= */
static void Clock_Init(void)
{
    RCC->CR |= RCC_CR_HSION;
    while (!(RCC->CR & RCC_CR_HSIRDY)) {
    }

    /* PWR scale 2 untuk 84 MHz */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_VOS;

    /* Flash latency 2 WS */
    FLASH->ACR = FLASH_ACR_LATENCY_2WS |
                 FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;

    /* PLL: 16 / 16 * 336 / 4 = 84 MHz */
    RCC->PLLCFGR = (16u << RCC_PLLCFGR_PLLM_Pos) |
                   (336u << RCC_PLLCFGR_PLLN_Pos) |
                   RCC_PLLCFGR_PLLP_0 |            /* PLLP=4 -> /4 (84 MHz) */
                   (7u << RCC_PLLCFGR_PLLQ_Pos) |
                   RCC_PLLCFGR_PLLSRC_HSI;
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) {
    }

    RCC->CFGR = RCC_CFGR_SW_PLL;   /* sysclk = PLL */
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {
    }

    /* APB1 = /2 (42 MHz), APB2 = /1 (84 MHz) */
    RCC->CFGR &= ~(RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2 | RCC_CFGR_HPRE);
    RCC->CFGR |= RCC_CFGR_PPRE1_DIV2;

    SystemCoreClock = 84000000u;
}

/* ============================ SysTick 1 ms ================================ */
static void SysTick_Init(void)
{
    SysTick_Config(SystemCoreClock / 1000u);
    NVIC_SetPriority(SysTick_IRQn, 0u);
}

/* Public: dipanggil app_core saat bangun dari STOP untuk pulihkan clock. */
void SystemClock_Config(void)
{
    Clock_Init();
    SysTick_Init();
}

/* ============================ GPIO ======================================== */
static void GPIO_Init(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;

    /* PA0..PA7 output */
    GPIOA->MODER &= ~0x0000FFFFu;
    GPIOA->MODER |= 0x00005555u;
    GPIOA->OTYPER &= ~0x00FFu;       /* push-pull */

    /* PB12 (LED_MODE) output */
    GPIOB->MODER &= ~(3u << (12u * 2u));
    GPIOB->MODER |= (1u << (12u * 2u));

    /* PB10 (BTN1), PB14 (BTN3) input pull-up */
    GPIOB->MODER &= ~((3u << (10u * 2u)) | (3u << (14u * 2u)));
    GPIOB->PUPDR &= ~((3u << (10u * 2u)) | (3u << (14u * 2u)));
    GPIOB->PUPDR |= (1u << (10u * 2u)) | (1u << (14u * 2u));

    /* PB13 (BTN2) input pull-up (EXTI) */
    GPIOB->MODER &= ~(3u << (13u * 2u));
    GPIOB->PUPDR &= ~(3u << (13u * 2u));
    GPIOB->PUPDR |= (1u << (13u * 2u));

    /* PB0 (POT) + PB1 (KY-037) analog */
    GPIOB->MODER |= (3u << (0u * 2u)) | (3u << (1u * 2u));  /* analog mode */
}

/* ============================ EXTI13 (PB13) =============================== */
static void EXTI_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;

    SYSCFG->EXTICR[3] &= ~SYSCFG_EXTICR4_EXTI13;
    SYSCFG->EXTICR[3] |= SYSCFG_EXTICR4_EXTI13_PB;

    EXTI->IMR  |= EXTI_IMR_MR13;
    EXTI->RTSR &= ~EXTI_RTSR_TR13;      /* falling edge only */
    EXTI->FTSR |= EXTI_FTSR_TR13;

    NVIC_SetPriority(EXTI15_10_IRQn, 5u);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* ============================ ADC1 (PB0 = IN8) ============================ */
static void ADC_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;

    ADC->CCR = ADC_CCR_ADCPRE_0;       /* PCLK2 / 4 = 21 MHz */

    ADC1->SQR1 = 0u;                   /* 1 conversion */
    ADC1->SQR3 = POT_ADC_CH;           /* channel 8 */
    /* Sample time ch8 (POT) & ch9 (KY-037) -> 480 cycle di SMPR1 (ch0..9). */
    ADC1->SMPR1 |= (0x7u << (POT_ADC_CH * 3u)) | (0x7u << (KY_ADC_CH * 3u));
    ADC1->CR1 &= ~ADC_CR1_RES;         /* 12-bit */
    ADC1->CR2 |= ADC_CR2_ADON;
}

/* ============================ TIM3 (PWM base) ============================= */
static void TIM3_Init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;

    TIM3->PSC  = 0u;
    TIM3->ARR  = (84000000u / 25000u) - 1u;
    TIM3->DIER |= TIM_DIER_UIE;
    TIM3->CR1  |= TIM_CR1_CEN;

    NVIC_SetPriority(TIM3_IRQn, 6u);
    NVIC_EnableIRQ(TIM3_IRQn);
}

/* ============================ IRQ Handlers ================================ */
void SysTick_Handler(void)
{
    App_SysTick_ISR();
}

void EXTI15_10_IRQHandler(void)
{
    App_EXTI_ISR();
}

void TIM3_IRQHandler(void)
{
    App_TIM3_ISR();
}
