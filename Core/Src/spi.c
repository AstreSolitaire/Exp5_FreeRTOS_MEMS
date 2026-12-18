/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    spi.c
  * @brief   SPI1 初始化（用于访问板载 LIS3DSH 三轴加速度计）
  *
  * 配置要点：
  *   主机模式、全双工、8 位、MSB 先发、Mode 0（CPOL=0，CPHA=1Edge）
  *   软件 NSS（片选由 PE3 手动控制）
  *   APB2 = 84 MHz，预分频 16 -> 5.25 MHz（LIS3DSH 上限 10 MHz）
  * 引脚：PA5=SCK，PA6=MISO，PA7=MOSI，复用 AF5。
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
#include "spi.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

SPI_HandleTypeDef hspi1;

/* SPI1 初始化：主机、8 位、Mode 0、5.25 MHz、软件片选 */
void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;                 /* STM32 作主机 */
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;       /* 全双工：MOSI + MISO */
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;           /* 8 位数据帧 */
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;         /* 空闲时 SCK 为低 */
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;             /* 第一个边沿采样（Mode 0） */
  hspi1.Init.NSS = SPI_NSS_SOFT;                     /* 片选由软件控制 PE3 */
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;  /* 84 MHz / 16 = 5.25 MHz */
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;            /* 高位先发 */
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;            /* 不使用 TI 帧格式 */
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;   /* 不计算 CRC */
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/* SPI1 底层初始化：开时钟，把 PA5/PA6/PA7 复用为 AF5 */
void HAL_SPI_MspInit(SPI_HandleTypeDef* spiHandle)
{

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if(spiHandle->Instance==SPI1)
  {
  /* USER CODE BEGIN SPI1_MspInit 0 */

  /* USER CODE END SPI1_MspInit 0 */
    /* 使能 SPI1 时钟 */
    __HAL_RCC_SPI1_CLK_ENABLE();

    __HAL_RCC_GPIOA_CLK_ENABLE();
    /** SPI1 引脚复用：
    PA5     ------> SPI1_SCK
    PA6     ------> SPI1_MISO
    PA7     ------> SPI1_MOSI
    */
    GPIO_InitStruct.Pin = SPI1_SCK_Pin|SPI1_MISO_Pin|SPI1_MOSI_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;          /* 复用推挽 */
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF5_SPI1;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* USER CODE BEGIN SPI1_MspInit 1 */

  /* USER CODE END SPI1_MspInit 1 */
  }
}

/* SPI1 反初始化：关时钟、恢复引脚（本工程不会调用） */
void HAL_SPI_MspDeInit(SPI_HandleTypeDef* spiHandle)
{

  if(spiHandle->Instance==SPI1)
  {
  /* USER CODE BEGIN SPI1_MspDeInit 0 */

  /* USER CODE END SPI1_MspDeInit 0 */
    /* 关闭 SPI1 时钟 */
    __HAL_RCC_SPI1_CLK_DISABLE();

    /** SPI1 引脚恢复为普通 GPIO：
    PA5     ------> SPI1_SCK
    PA6     ------> SPI1_MISO
    PA7     ------> SPI1_MOSI
    */
    HAL_GPIO_DeInit(GPIOA, SPI1_SCK_Pin|SPI1_MISO_Pin|SPI1_MOSI_Pin);

  /* USER CODE BEGIN SPI1_MspDeInit 1 */

  /* USER CODE END SPI1_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
