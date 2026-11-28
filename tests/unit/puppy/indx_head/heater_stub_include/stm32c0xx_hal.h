/// @file
/// The part of the STM32C0 HAL that heater.cpp uses, for a host test of heater.cpp.
#pragma once

#include <cstdint>

struct TIM_TypeDef {
    uint32_t CR1, DIER, SR, EGR, CNT, ARR, CCR1;
};
inline TIM_TypeDef tim16_stub;
#define TIM16 (&tim16_stub)

#define TIM_CR1_CEN  (1u << 0)
#define TIM_CR1_OPM  (1u << 3)
#define TIM_DIER_UIE (1u << 0)
#define TIM_EGR_UG   (1u << 0)

#define SET_BIT(REG, BIT)   ((REG) |= (BIT))
#define CLEAR_BIT(REG, BIT) ((REG) &= ~(BIT))
#define WRITE_REG(REG, VAL) ((REG) = (VAL))

enum HAL_StatusTypeDef {
    HAL_OK,
    HAL_ERROR,
};

struct ADC_HandleTypeDef {};

HAL_StatusTypeDef HAL_ADC_Start_DMA(ADC_HandleTypeDef *hadc, uint32_t *data, uint32_t length);
HAL_StatusTypeDef HAL_ADC_Stop_DMA(ADC_HandleTypeDef *hadc);
uint32_t HAL_GetTick();
