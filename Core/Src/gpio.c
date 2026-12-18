/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    gpio.c
  * @brief   GPIO 引脚初始化
  *
  * 本文件配置实验五用到的普通 GPIO：
  *   PE3          -> LIS3DSH 片选 CS，推挽输出，上电置高（空闲时片选无效）
  *   PD13/PD12/PD14/PD15 -> 4 颗方向指示灯 LD3/LD4/LD5/LD6，推挽输出
  *   PE0          -> LIS3DSH INT1（DRDY），上升沿触发 EXTI0
  * PA2/PA3（USART2）、PA5/PA6/PA7（SPI1）在各自外设的 MspInit 中配置。
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "gpio.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*----------------------------------------------------------------------------*/
/* Configure GPIO                                                             */
/*----------------------------------------------------------------------------*/
/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

/** 按上面的引脚表把 GPIO 配成输出 / 输入 / 中断模式：
        * 输出：LED、片选
        * 输入：预留
        * EXTI：INT1 数据就绪
*/
void MX_GPIO_Init(void)
{

  GPIO_InitTypeDef GPIO_InitStruct = {0};

  /* 使能 GPIOE（PE3/PE0）、GPIOH（外部晶振）、GPIOA（串口/SPI）、GPIOD（LED）时钟 */
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /* 片选初始电平：拉高，LIS3DSH 处于未选中状态 */
  HAL_GPIO_WritePin(LIS3DSH_CS_GPIO_Port, LIS3DSH_CS_Pin, GPIO_PIN_SET);

  /* 4 颗 LED 初始电平：全部熄灭（共阳/共阴以板子为准，这里低电平灭） */
  HAL_GPIO_WritePin(GPIOD, LD4_Pin|LD3_Pin|LD5_Pin|LD6_Pin, GPIO_PIN_RESET);

  /* PE3：片选，推挽输出；SPI 速率 5.25 MHz，用最高翻转速度 */
  GPIO_InitStruct.Pin = LIS3DSH_CS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(LIS3DSH_CS_GPIO_Port, &GPIO_InitStruct);

  /* PD12~PD15：4 颗 LED，推挽输出，低速即可（只做指示灯） */
  GPIO_InitStruct.Pin = LD4_Pin|LD3_Pin|LD5_Pin|LD6_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* PE0：LIS3DSH INT1，上升沿中断，下拉（传感器未输出时保持低电平） */
  GPIO_InitStruct.Pin = LIS3DSH_INT1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_PULLDOWN;
  HAL_GPIO_Init(LIS3DSH_INT1_GPIO_Port, &GPIO_InitStruct);

  /* EXTI0 中断：抢占优先级 5。
     5 正好等于 FreeRTOS 的 configMAX_SYSCALL_INTERRUPT_PRIORITY，
     按规则可以使用 ...FromISR() API；本工程中断里只置标志，执行时间更短。 */
  HAL_NVIC_SetPriority(EXTI0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);

}

/* USER CODE BEGIN 2 */

/* USER CODE END 2 */
