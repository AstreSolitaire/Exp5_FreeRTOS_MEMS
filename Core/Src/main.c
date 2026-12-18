/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : 实验五主程序：HAL 初始化 + RTC 初值 + 启动 FreeRTOS 调度器
  *
  * 启动顺序：
  *   HAL_Init()              复位外设、配置 SysTick 作为 HAL 时基（1 kHz）
  *   SystemClock_Config()    HSE 8 MHz -> PLL -> SYSCLK 168 MHz
  *   MX_GPIO/RTC/SPI1/USART2 外设初始化（CubeMX 生成）
  *   USER CODE 2             给 RTC 写入一个确定的初始时间
  *   MX_FREERTOS_Init()      创建队列/互斥量和 6 个任务
  *   osKernelStart()         启动调度器，此后由 FreeRTOS 接管 CPU
  *
  * 注意：本工程的任务函数、LIS3DSH 驱动、串口协议都在 freertos.c 中，
  *       main.c 只负责“把系统带起来”。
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
#include "main.h"
#include "cmsis_os.h"      /* CMSIS-RTOS V1 封装：osKernelStart / osThreadCreate */
#include "rtc.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
void MX_FREERTOS_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  应用程序入口
  * @retval int（正常情况下不会返回，调度器会接管 CPU）
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* 复位所有外设、初始化 Flash 接口，并把 SysTick 配成 1 kHz 的 HAL 时基 */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* 配置系统时钟：HSE 8 MHz -> PLL -> 168 MHz */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* 初始化 CubeMX 中配置的外设：
     GPIO（4 颗 LED、PE3 片选、PE0 INT1）、RTC、SPI1、USART2 */
  MX_GPIO_Init();
  MX_RTC_Init();
  MX_SPI1_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  /* 给 RTC 一个确定的初始时间：2025-12-05 09:00:00
     之后可在上位机发送 $0,1,YYMMDD,HHMMSS* 修改 */
  {
    RTC_TimeTypeDef t0 = {0};
    RTC_DateTypeDef d0 = {0};

    t0.Hours   = 9;
    t0.Minutes = 0;
    t0.Seconds = 0;
    t0.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    t0.StoreOperation = RTC_STOREOPERATION_RESET;
    d0.WeekDay = RTC_WEEKDAY_FRIDAY;
    d0.Month   = RTC_MONTH_DECEMBER;
    d0.Date    = 5;
    d0.Year    = 25;
    (void)HAL_RTC_SetTime(&hrtc, &t0, RTC_FORMAT_BIN);
    (void)HAL_RTC_SetDate(&hrtc, &d0, RTC_FORMAT_BIN);
  }
  /* USER CODE END 2 */

  /* 创建 FreeRTOS 对象（互斥量、队列）并创建 6 个任务。
     此时调度器还没启动，任务只是被挂到就绪链表，不会运行。 */
  MX_FREERTOS_Init();

  /* 启动调度器：开始按优先级调度，正常情况下不会返回 */
  osKernelStart();

  /* 只有调度器启动失败（例如堆不足）才会走到这里 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief  系统时钟配置
  * @retval None
  *
  * HSE = 8 MHz，PLL 配置 M=8 / N=336 / P=2：
  *   VCO 输入 = 8 MHz / 8 = 1 MHz
  *   VCO 输出 = 1 MHz × 336 = 336 MHz
  *   SYSCLK   = 336 MHz / 2 = 168 MHz
  * APB1 = 168/4 = 42 MHz，APB2 = 168/2 = 84 MHz
  * 同时打开 LSI（32 kHz）给 RTC 使用。
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** 打开电源时钟，选择电压调节器 Scale1（168 MHz 必需） */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** 配置振荡器：HSE 外部晶振 + LSI（RTC 时钟源）+ PLL */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** 配置总线分频：AHB=168 MHz，APB1=42 MHz，APB2=84 MHz */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  /* 168 MHz 需要 5 个 Flash 等待周期 */
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  错误处理：关闭中断并停在这里
  * @retval None
  * @note   用调试器暂停时可从这里回溯是哪一步初始化失败
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  参数断言失败回调（仅在 USE_FULL_ASSERT 打开时编译）
  * @param  file: 源文件名
  * @param  line: 出错行号
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  (void)file;
  (void)line;
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
