/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : 实验五：基于 FreeRTOS 的 LIS3DSH 加速度计应用
  *
  * 6 个任务（CubeMX 创建，CMSIS-RTOS V1 接口）：
  *   LED1_Task   (Low)         +X 方向灯 LD3，方向匹配时 150 ms 翻转闪亮
  *   LED2_Task   (Low)         -X 方向灯 LD4
  *   LED3_Task   (Low)         +Y 方向灯 LD5
  *   LED4_Task   (Low)         -Y 方向灯 LD6
  *   Sensor_Task (Normal)      周期读取 LIS3DSH，更新方向，每 200 ms 送一帧样本
  *   Uart_Task   (BelowNormal) 从队列取样本，把 RTC 时间 / 三轴 / 方向发往上位机
  *
  * 任务间通信：
  *   全局方向 g_dir   Sensor_Task 写，4 个 LED 任务读（只需一个字节）
  *   队列 s_sampleQ   Sensor_Task -> Uart_Task 传递加速度样本
  *   互斥量 s_printMtx 串口打印互斥，避免多任务输出交叉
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
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdarg.h>
#include "queue.h"
#include "semphr.h"
#include "rtc.h"
#include "spi.h"
#include "usart.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* 运动方向：4 个方向各对应一颗 LED，FLAT 表示平放静止 */
typedef enum
{
  DIR_FLAT = 0,
  DIR_PX,           /* +X -> LD3 */
  DIR_NX,           /* -X -> LD4 */
  DIR_PY,           /* +Y -> LD5 */
  DIR_NY            /* -Y -> LD6 */
} Dir_t;

/* 一帧加速度样本：Sensor_Task -> Uart_Task */
typedef struct
{
  int16_t  x;       /* mg */
  int16_t  y;
  int16_t  z;
  uint16_t mag;     /* 合加速度 |a|，mg */
  uint8_t  dir;     /* Dir_t */
} Sample_t;

/* 每颗方向灯：端口、引脚、对应的方向 */
typedef struct
{
  GPIO_TypeDef *port;
  uint16_t      pin;
  Dir_t         dir;
} Led_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* LIS3DSH 寄存器 */
#define LIS3DSH_WHO_AM_I   0x0F
#define LIS3DSH_CTRL_REG3  0x23    /* DRDY->INT1 */
#define LIS3DSH_CTRL_REG4  0x20    /* ODR、三轴使能 */
#define LIS3DSH_CTRL_REG5  0x24    /* 量程、SPI 线数 */
#define LIS3DSH_OUT_X_L    0x28    /* X/Y/Z 输出起始地址 */

#define CS_LOW()           HAL_GPIO_WritePin(LIS3DSH_CS_GPIO_Port, LIS3DSH_CS_Pin, GPIO_PIN_RESET)
#define CS_HIGH()          HAL_GPIO_WritePin(LIS3DSH_CS_GPIO_Port, LIS3DSH_CS_Pin, GPIO_PIN_SET)

#define SAMPLE_MS          20      /* 采样周期，DRDY 未到时兜底 */
#define PUSH_MS            200     /* 上传样本周期（5 Hz） */
#define STAT_MS            10000   /* 统计行周期 */
#define DIR_ENTER_MG       500     /* 进入方向的阈值 */
#define DIR_LEAVE_MG       350     /* 退出方向的阈值（迟滞） */
#define FF_MG              300     /* 自由落体：|a| 低于该值 */
#define HG_MG              1500    /* 超阈值：单轴大于该值 */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */
static QueueHandle_t      s_sampleQ;        /* Sensor -> Uart 样本队列 */
static SemaphoreHandle_t  s_printMtx;       /* 串口打印互斥量 */

static volatile Dir_t    g_dir = DIR_FLAT;  /* 当前方向：Sensor 写，LED 任务读 */
static volatile uint8_t  s_drdy;            /* INT1 数据就绪标志 */
static volatile uint32_t s_drdyCnt;         /* DRDY 中断计数 */
static volatile uint8_t  s_rxByte;          /* 串口接收单字节 */
static volatile uint8_t  s_cmdRdy;          /* 收到完整命令帧 */
static volatile uint32_t s_rxCnt;
static volatile uint32_t s_errCnt;
static volatile uint32_t s_dropCnt;
static char              s_cmd[32];
static uint8_t           s_cmdLen;
static uint8_t           s_inFrame;
static volatile uint8_t  s_stream = 1;      /* 1 = 持续上传数据行 */

/* 4 颗方向灯，顺序与 StartLED1~4Task 一致 */
static const Led_t s_leds[4] =
{
  { LD3_GPIO_Port, LD3_Pin, DIR_PX },
  { LD4_GPIO_Port, LD4_Pin, DIR_NX },
  { LD5_GPIO_Port, LD5_Pin, DIR_PY },
  { LD6_GPIO_Port, LD6_Pin, DIR_NY },
};

static const char *const s_dirName[] = { "FLAT", "+X", "-X", "+Y", "-Y" };
/* USER CODE END Variables */
osThreadId LED1_TaskHandle;
osThreadId LED2_TaskHandle;
osThreadId LED3_TaskHandle;
osThreadId LED4_TaskHandle;
osThreadId Sensor_TaskHandle;
osThreadId Uart_TaskHandle;

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */
static void     LIS3DSH_Write(uint8_t reg, uint8_t val);
static uint8_t  LIS3DSH_Read(uint8_t reg);
static uint8_t  LIS3DSH_Init(void);
static void     LIS3DSH_GetXYZ(int16_t *x, int16_t *y, int16_t *z);
static uint16_t Mag_mg(int16_t x, int16_t y, int16_t z);
static Dir_t    Dir_Update(int16_t x, int16_t y);
static void     LED_Run(const Led_t *led);
static void     App_Print(const char *fmt, ...);
static void     Uart_Cmd(char *s);
/* USER CODE END FunctionPrototypes */

void StartLED1Task(void const * argument);
void StartLED2Task(void const * argument);
void StartLED3Task(void const * argument);
void StartLED4Task(void const * argument);
void StartSensorTask(void const * argument);
void StartUartTask(void const * argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* GetIdleTaskMemory prototype (linked to static allocation support) */
void vApplicationGetIdleTaskMemory( StaticTask_t **ppxIdleTaskTCBBuffer, StackType_t **ppxIdleTaskStackBuffer, uint32_t *pulIdleTaskStackSize );

/* Hook prototypes */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);
void vApplicationMallocFailedHook(void);

/* USER CODE BEGIN 4 */
/* 栈溢出钩子：停在这里，便于调试器定位是哪个任务栈不够 */
__weak void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName)
{
  (void)xTask;
  (void)pcTaskName;
  taskDISABLE_INTERRUPTS();
  for (;;)
  {
  }
}
/* USER CODE END 4 */

/* USER CODE BEGIN 5 */
/* 堆分配失败钩子 */
__weak void vApplicationMallocFailedHook(void)
{
  taskDISABLE_INTERRUPTS();
  for (;;)
  {
  }
}
/* USER CODE END 5 */

/* USER CODE BEGIN GET_IDLE_TASK_MEMORY */
/* 空闲任务使用静态分配，不占 FreeRTOS 的 heap_4 堆 */
static StaticTask_t xIdleTaskTCBBuffer;
static StackType_t xIdleStack[configMINIMAL_STACK_SIZE];

void vApplicationGetIdleTaskMemory( StaticTask_t **ppxIdleTaskTCBBuffer, StackType_t **ppxIdleTaskStackBuffer, uint32_t *pulIdleTaskStackSize )
{
  *ppxIdleTaskTCBBuffer = &xIdleTaskTCBBuffer;
  *ppxIdleTaskStackBuffer = &xIdleStack[0];
  *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
  /* place for user code */
}
/* USER CODE END GET_IDLE_TASK_MEMORY */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  s_printMtx = xSemaphoreCreateMutex();
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  s_sampleQ = xQueueCreate(8, sizeof(Sample_t));
  /* USER CODE END RTOS_QUEUES */

  /* 创建 6 个任务：LED1~4 方向灯（Low），Sensor 采样（Normal），Uart 上传（BelowNormal） */
  /* definition and creation of LED1_Task */
  osThreadDef(LED1_Task, StartLED1Task, osPriorityLow, 0, 128);
  LED1_TaskHandle = osThreadCreate(osThread(LED1_Task), NULL);

  /* definition and creation of LED2_Task */
  osThreadDef(LED2_Task, StartLED2Task, osPriorityLow, 0, 128);
  LED2_TaskHandle = osThreadCreate(osThread(LED2_Task), NULL);

  /* definition and creation of LED3_Task */
  osThreadDef(LED3_Task, StartLED3Task, osPriorityLow, 0, 128);
  LED3_TaskHandle = osThreadCreate(osThread(LED3_Task), NULL);

  /* definition and creation of LED4_Task */
  osThreadDef(LED4_Task, StartLED4Task, osPriorityLow, 0, 128);
  LED4_TaskHandle = osThreadCreate(osThread(LED4_Task), NULL);

  /* definition and creation of Sensor_Task */
  osThreadDef(Sensor_Task, StartSensorTask, osPriorityNormal, 0, 256);
  Sensor_TaskHandle = osThreadCreate(osThread(Sensor_Task), NULL);

  /* definition and creation of Uart_Task */
  osThreadDef(Uart_Task, StartUartTask, osPriorityBelowNormal, 0, 384);
  Uart_TaskHandle = osThreadCreate(osThread(Uart_Task), NULL);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

}

/* USER CODE BEGIN Header_StartLED1Task */
/**
  * @brief  LED1 任务：+X 方向指示灯 LD3（PD13，橙）
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartLED1Task */
void StartLED1Task(void const * argument)
{
  /* USER CODE BEGIN StartLED1Task */
  (void)argument;
  LED_Run(&s_leds[0]);
  /* USER CODE END StartLED1Task */
}

/* USER CODE BEGIN Header_StartLED2Task */
/**
  * @brief  LED2 任务：-X 方向指示灯 LD4（PD12，绿）
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartLED2Task */
void StartLED2Task(void const * argument)
{
  /* USER CODE BEGIN StartLED2Task */
  (void)argument;
  LED_Run(&s_leds[1]);
  /* USER CODE END StartLED2Task */
}

/* USER CODE BEGIN Header_StartLED3Task */
/**
  * @brief  LED3 任务：+Y 方向指示灯 LD5（PD14，红）
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartLED3Task */
void StartLED3Task(void const * argument)
{
  /* USER CODE BEGIN StartLED3Task */
  (void)argument;
  LED_Run(&s_leds[2]);
  /* USER CODE END StartLED3Task */
}

/* USER CODE BEGIN Header_StartLED4Task */
/**
  * @brief  LED4 任务：-Y 方向指示灯 LD6（PD15，蓝）
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartLED4Task */
void StartLED4Task(void const * argument)
{
  /* USER CODE BEGIN StartLED4Task */
  (void)argument;
  LED_Run(&s_leds[3]);
  /* USER CODE END StartLED4Task */
}

/* USER CODE BEGIN Header_StartSensorTask */
/**
  * @brief  加速度计任务：自检 -> 周期采样 -> 方向判决 -> 队列
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartSensorTask */
void StartSensorTask(void const * argument)
{
  /* USER CODE BEGIN StartSensorTask */
  int16_t  x = 0, y = 0, z = 0;
  uint16_t mag;
  uint32_t now, lastSample, lastPush, ffCnt = 0, ffTick = 0, hgTick = 0;

  (void)argument;

  /* 上电自检：失败时 LD5 翻转并每秒重试 */
  while (LIS3DSH_Init() == 0)
  {
    App_Print("[ERR] WHO_AM_I != 0x3F, check SPI1/CS wiring\r\n");
    HAL_GPIO_TogglePin(LD5_GPIO_Port, LD5_Pin);
    osDelay(1000);
  }
  HAL_GPIO_WritePin(LD5_GPIO_Port, LD5_Pin, GPIO_PIN_RESET);
  App_Print("[OK] LIS3DSH ready: 100 Hz, +-2 g\r\n");

  lastSample = lastPush = xTaskGetTickCount();

  for (;;)
  {
    now = xTaskGetTickCount();

    /* INT1(DRDY) 到来立即读；20 ms 没有中断则轮询兜底 */
    if (s_drdy || (now - lastSample) >= pdMS_TO_TICKS(SAMPLE_MS))
    {
      s_drdy = 0;
      lastSample = now;

      LIS3DSH_GetXYZ(&x, &y, &z);
      g_dir = Dir_Update(x, y);           /* LED 任务直接依据 g_dir 闪灯 */
      mag = Mag_mg(x, y, z);

      /* 自由落体：连续 5 帧 |a| < 300 mg，2 s 内只报一次 */
      if (mag < FF_MG)
      {
        if ((++ffCnt >= 5) && ((now - ffTick) > pdMS_TO_TICKS(2000)))
        {
          ffTick = now;
          App_Print("[EVT] FREE-FALL |a|=%u mg\r\n", mag);
        }
      }
      else
      {
        ffCnt = 0;
      }

      /* 超阈值：单轴 > 1.5 g，1 s 内只报一次 */
      if (((x > HG_MG) || (x < -HG_MG) ||
           (y > HG_MG) || (y < -HG_MG) ||
           (z > HG_MG) || (z < -HG_MG)) &&
          ((now - hgTick) > pdMS_TO_TICKS(1000)))
      {
        hgTick = now;
        App_Print("[EVT] HIGH-G X=%d Y=%d Z=%d\r\n", x, y, z);
      }

      /* 每 200 ms 送一帧给串口任务；队列满则丢弃并计数 */
      if ((now - lastPush) >= pdMS_TO_TICKS(PUSH_MS))
      {
        Sample_t s;
        lastPush = now;
        s.x   = x;
        s.y   = y;
        s.z   = z;
        s.mag = mag;
        s.dir = (uint8_t)g_dir;
        if (xQueueSend(s_sampleQ, &s, 0) != pdPASS)
        {
          s_dropCnt++;
        }
      }
    }

    osDelay(10);                     /* 10 ms 循环节拍，及时响应 DRDY */
  }
  /* USER CODE END StartSensorTask */
}

/* USER CODE BEGIN Header_StartUartTask */
/**
  * @brief  串口任务：取样本 -> 组帧上传；处理命令与统计行
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartUartTask */
void StartUartTask(void const * argument)
{
  /* USER CODE BEGIN StartUartTask */
  Sample_t s;
  uint32_t lastStat, lastIdle;
  RTC_TimeTypeDef t;
  RTC_DateTypeDef d;

  (void)argument;

  App_Print("\r\n** Experiment 5: FreeRTOS + LIS3DSH **\r\n");
  App_Print("Tasks: LED1..4(Low) Sensor(Normal) UART(BelowNormal), USART2 9600-8-N-1\r\n");

  (void)HAL_UART_Receive_IT(&huart2, (uint8_t *)&s_rxByte, 1);

  lastStat = lastIdle = xTaskGetTickCount();

  for (;;)
  {
    uint32_t now = xTaskGetTickCount();

    /* 取一帧样本（最多等 200 ms），数据流打开时格式化上传 */
    if ((xQueueReceive(s_sampleQ, &s, pdMS_TO_TICKS(200)) == pdPASS) && s_stream)
    {
      (void)HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
      (void)HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);
      App_Print("%02d:%02d:%02d  X=%+05d Y=%+05d Z=%+05d mg |a|=%4u mg %s\r\n",
                t.Hours, t.Minutes, t.Seconds,
                s.x, s.y, s.z, s.mag, s_dirName[s.dir]);
    }

    /* 数据流关闭时每秒打印一次时间 */
    if (!s_stream && ((now - lastIdle) >= pdMS_TO_TICKS(1000)))
    {
      lastIdle = now;
      (void)HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
      App_Print("%02d:%02d:%02d  [stream OFF]\r\n", t.Hours, t.Minutes, t.Seconds);
    }

    /* 串口命令（中断收齐一帧后置标志） */
    if (s_cmdRdy)
    {
      s_cmdRdy = 0;
      App_Print("[RX] $%s*\r\n", s_cmd);
      Uart_Cmd(s_cmd);
    }

    /* 每 10 s 统计：DRDY 计数、接收、错误、丢帧、剩余堆 */
    if ((now - lastStat) >= pdMS_TO_TICKS(STAT_MS))
    {
      lastStat = now;
      App_Print("[STAT] drdy=%lu rx=%lu err=%lu drop=%lu heap=%u\r\n",
                (unsigned long)s_drdyCnt, (unsigned long)s_rxCnt,
                (unsigned long)s_errCnt, (unsigned long)s_dropCnt,
                (unsigned)xPortGetFreeHeapSize());
    }
  }
  /* USER CODE END StartUartTask */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* ==========================================================================
 * 用户代码（放在 USER CODE Application 区，CubeMX 重新生成时保留）
 * ========================================================================== */

/* ------------------------------ LIS3DSH 驱动 ------------------------------ */
static void LIS3DSH_Write(uint8_t reg, uint8_t val)
{
  uint8_t buf[2] = { reg, val };
  CS_LOW();
  (void)HAL_SPI_Transmit(&hspi1, buf, 2, 10);
  CS_HIGH();
}

static uint8_t LIS3DSH_Read(uint8_t reg)
{
  uint8_t tx[2] = { (uint8_t)(reg | 0x80), 0x00 };
  uint8_t rx[2];
  CS_LOW();
  (void)HAL_SPI_TransmitReceive(&hspi1, tx, rx, 2, 10);
  CS_HIGH();
  return rx[1];
}

/* 自检 -> 配置 100 Hz / ±2 g / DRDY 送 INT1 */
static uint8_t LIS3DSH_Init(void)
{
  if (LIS3DSH_Read(LIS3DSH_WHO_AM_I) != 0x3F)
  {
    return 0;
  }
  LIS3DSH_Write(LIS3DSH_CTRL_REG5, 0x00);   /* ±2 g，4 线 SPI */
  LIS3DSH_Write(LIS3DSH_CTRL_REG4, 0x67);   /* 100 Hz，BDU，三轴使能 */
  LIS3DSH_Write(LIS3DSH_CTRL_REG3, 0xF8);   /* DRDY -> INT1 */
  return 1;
}

/* 读三轴并换算为 mg：±2 g 时 0.06 mg/LSB */
static void LIS3DSH_GetXYZ(int16_t *x, int16_t *y, int16_t *z)
{
  uint8_t b[6];
  uint8_t i;

  for (i = 0; i < 6; i++)
  {
    b[i] = LIS3DSH_Read((uint8_t)(LIS3DSH_OUT_X_L + i));
  }
  *x = (int16_t)(((uint16_t)b[1] << 8) | b[0]) * 6 / 100;
  *y = (int16_t)(((uint16_t)b[3] << 8) | b[2]) * 6 / 100;
  *z = (int16_t)(((uint16_t)b[5] << 8) | b[4]) * 6 / 100;
}

/* 整数开平方求合加速度，避免浮点运算 */
static uint16_t Mag_mg(int16_t x, int16_t y, int16_t z)
{
  uint32_t v = (uint32_t)((int32_t)x * x + (int32_t)y * y + (int32_t)z * z);
  uint32_t r = 0, bit = 1UL << 30;

  while (bit > v)
  {
    bit >>= 2;
  }
  while (bit)
  {
    if (v >= r + bit)
    {
      v -= r + bit;
      r = (r >> 1) + bit;
    }
    else
    {
      r >>= 1;
    }
    bit >>= 2;
  }
  return (uint16_t)r;
}

/* 方向判决：X/Y 谁占优取谁；进入 500 mg、退出 350 mg 形成迟滞，防临界抖动 */
static Dir_t Dir_Update(int16_t x, int16_t y)
{
  int16_t ax = (x < 0) ? (int16_t)-x : x;
  int16_t ay = (y < 0) ? (int16_t)-y : y;

  if ((g_dir == DIR_PX) && (x >  DIR_LEAVE_MG)) return DIR_PX;
  if ((g_dir == DIR_NX) && (x < -DIR_LEAVE_MG)) return DIR_NX;
  if ((g_dir == DIR_PY) && (y >  DIR_LEAVE_MG)) return DIR_PY;
  if ((g_dir == DIR_NY) && (y < -DIR_LEAVE_MG)) return DIR_NY;

  if ((ax < DIR_ENTER_MG) && (ay < DIR_ENTER_MG))
  {
    return DIR_FLAT;
  }
  if (ax >= ay)
  {
    return (x > 0) ? DIR_PX : DIR_NX;
  }
  return (y > 0) ? DIR_PY : DIR_NY;
}

/* 4 个 LED 任务共用的循环：方向匹配则 150 ms 翻转，否则熄灭并等 50 ms */
static void LED_Run(const Led_t *led)
{
  for (;;)
  {
    if (g_dir == led->dir)
    {
      HAL_GPIO_TogglePin(led->port, led->pin);
      osDelay(150);
    }
    else
    {
      HAL_GPIO_WritePin(led->port, led->pin, GPIO_PIN_RESET);
      osDelay(50);
    }
  }
}

/* 串口打印：多任务共用，互斥量保证一行输出完整 */
static void App_Print(const char *fmt, ...)
{
  char buf[128];
  va_list ap;
  int n;

  va_start(ap, fmt);
  n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n <= 0)
  {
    return;
  }
  if (n >= (int)sizeof(buf))
  {
    n = (int)sizeof(buf) - 1;
  }

  (void)xSemaphoreTake(s_printMtx, portMAX_DELAY);
  (void)HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)n, 500);
  (void)xSemaphoreGive(s_printMtx);
}

/* 命令处理：
   $0,1,YYMMDD,HHMMSS*  改 RTC 时间
   $0,5,0* / $0,5,1*    关 / 开数据流 */
static void Uart_Cmd(char *s)
{
  int addr, code, ymd = 0, hms = 0;
  RTC_TimeTypeDef t = {0};
  RTC_DateTypeDef d = {0};

  if (sscanf(s, "%d,%d,%d,%d", &addr, &code, &ymd, &hms) < 2)
  {
    return;
  }
  (void)addr;

  if (code == 5)
  {
    s_stream = (ymd != 0) ? 1 : 0;
    App_Print("[CMD] stream %s\r\n", s_stream ? "ON" : "OFF");
  }
  else if ((code == 1) && (ymd >= 100000) && (hms >= 100000))
  {
    t.Hours   = (uint8_t)(hms / 10000);
    t.Minutes = (uint8_t)(hms % 10000 / 100);
    t.Seconds = (uint8_t)(hms % 100);
    t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    t.StoreOperation = RTC_STOREOPERATION_RESET;
    d.Year  = (uint8_t)(ymd / 10000);
    d.Month = (uint8_t)(ymd % 10000 / 100);
    d.Date  = (uint8_t)(ymd % 100);
    d.WeekDay = RTC_WEEKDAY_MONDAY;
    (void)HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN);
    (void)HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN);
    App_Print("[RTC] 20%02d-%02d-%02d %02d:%02d:%02d\r\n",
              d.Year, d.Month, d.Date, t.Hours, t.Minutes, t.Seconds);
  }
}

/* ------------------- HAL 回调（中断上下文，只置标志） ------------------- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == LIS3DSH_INT1_Pin)
  {
    s_drdy = 1;
    s_drdyCnt++;
  }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  uint8_t c = s_rxByte;

  (void)huart;

  if (c == '$')
  {
    s_inFrame = 1;
    s_cmdLen = 0;
  }
  else if (s_inFrame && (c == '*'))
  {
    s_inFrame = 0;
    s_cmd[s_cmdLen] = '\0';
    s_cmdRdy = 1;
  }
  else if (s_inFrame && (s_cmdLen < (sizeof(s_cmd) - 1)))
  {
    s_cmd[s_cmdLen++] = (char)c;
  }
  s_rxCnt++;
  (void)HAL_UART_Receive_IT(&huart2, (uint8_t *)&s_rxByte, 1);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  (void)huart;
  s_errCnt++;
  __HAL_UART_CLEAR_OREFLAG(&huart2);
  (void)HAL_UART_Receive_IT(&huart2, (uint8_t *)&s_rxByte, 1);
}

/* USER CODE END Application */
