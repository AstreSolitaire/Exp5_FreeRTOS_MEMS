/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    usart.c
  * @brief   USART2 初始化（与上位机通信，实验五的“串口通信任务”使用）
  *
  * 配置：9600 bps，8 数据位，1 停止位，无校验，收发模式。
  * 引脚：PA2=TX，PA3=RX，复用 AF7。
  * 中断：接收中断用于逐字节组帧（$...* 命令），抢占优先级 5
  *       （等于 FreeRTOS 的 configMAX_SYSCALL_INTERRUPT_PRIORITY）。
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
#include "usart.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

UART_HandleTypeDef huart2;

/* USART2 初始化：9600-8-N-1，收发模式 */
void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 9600;                       /* 与 USB-TTL / 上位机一致 */
  huart2.Init.WordLength = UART_WORDLENGTH_8B;       /* 8 位数据 */
  huart2.Init.StopBits = UART_STOPBITS_1;            /* 1 位停止位 */
  huart2.Init.Parity = UART_PARITY_NONE;             /* 无校验 */
  huart2.Init.Mode = UART_MODE_TX_RX;                /* 收发都开 */
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;       /* 无硬件流控 */
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;   /* 16 倍过采样 */
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/* USART2 底层初始化：开时钟，PA2/PA3 复用为 AF7，并使能串口中断 */
void HAL_UART_MspInit(UART_HandleTypeDef* uartHandle)
{

  GPIO_InitTypeDef GPIO_InitStruct = {0};
  if(uartHandle->Instance==USART2)
  {
  /* USER CODE BEGIN USART2_MspInit 0 */

  /* USER CODE END USART2_MspInit 0 */
    /* 使能 USART2 时钟 */
    __HAL_RCC_USART2_CLK_ENABLE();

    __HAL_RCC_GPIOA_CLK_ENABLE();
    /** USART2 引脚复用：
    PA2     ------> USART2_TX
    PA3     ------> USART2_RX
    */
    GPIO_InitStruct.Pin = USART2_TX_Pin|USART2_RX_Pin;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;          /* 复用推挽 */
    GPIO_InitStruct.Pull = GPIO_PULLUP;              /* 空闲时保持高电平 */
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    /* 使能 USART2 中断：抢占优先级 5，允许调用 FreeRTOS 的 FromISR API */
    HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
  /* USER CODE BEGIN USART2_MspInit 1 */

  /* USER CODE END USART2_MspInit 1 */
  }
}

/* USART2 反初始化：关时钟、恢复引脚、关中断（本工程不会调用） */
void HAL_UART_MspDeInit(UART_HandleTypeDef* uartHandle)
{

  if(uartHandle->Instance==USART2)
  {
  /* USER CODE BEGIN USART2_MspDeInit 0 */

  /* USER CODE END USART2_MspDeInit 0 */
    /* 关闭 USART2 时钟 */
    __HAL_RCC_USART2_CLK_DISABLE();

    /** USART2 引脚恢复：
    PA2     ------> USART2_TX
    PA3     ------> USART2_RX
    */
    HAL_GPIO_DeInit(GPIOA, USART2_TX_Pin|USART2_RX_Pin);

    /* 关闭 USART2 中断 */
    HAL_NVIC_DisableIRQ(USART2_IRQn);
  /* USER CODE BEGIN USART2_MspDeInit 1 */

  /* USER CODE END USART2_MspDeInit 1 */
  }
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */
