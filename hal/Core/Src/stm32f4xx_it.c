/**
 ******************************************************************************
 * @file    stm32f4xx_it.c
 * @brief   Interrupt handlers. Semua rutin ISR pendek, tanpa HAL_Delay.
 ******************************************************************************
 */

#include "main.h"
#include "app_core.h"

extern TIM_HandleTypeDef htim3;

void NMI_Handler(void)
{
}

void HardFault_Handler(void)
{
    while (1) {
    }
}

void MemManage_Handler(void)
{
    while (1) {
    }
}

void BusFault_Handler(void)
{
    while (1) {
    }
}

void UsageFault_Handler(void)
{
    while (1) {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

void EXTI15_10_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(BTN2_PIN);
}

void TIM3_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim3);
}

/* Callback dari HAL (dipanggil dalam konteks ISR di atas). */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == BTN2_PIN) {
        App_EXTI_Button2_ISR();
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == PWM_TIM) {
        App_PWM_Tick_ISR();
    }
}
