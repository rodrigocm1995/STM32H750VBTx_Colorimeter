/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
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
#include "dma.h"
#include "i2c.h"
#include "quadspi.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "console_uart.h"
#include "w25q64_qspi.h"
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
static W25Q64_HandleTypeDef s_hFlash;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MPU_Config(void);
/* USER CODE BEGIN PFP */
static void App_RunW25Q64BringUpTest(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_QUADSPI_Init();
  MX_SPI1_Init();
  MX_I2C1_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  Console_Init(&huart1);
  HAL_Delay(300U);
  App_RunW25Q64BringUpTest();
  /* USER CODE END 2 */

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
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 5;
  RCC_OscInitStruct.PLL.PLLN = 192;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 4;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
static void App_RunW25Q64BringUpTest(void)
{
  Console_Printf("\r\n==================================================\r\n");
  Console_Printf("  STM32H750 Colorimeter 2.0 - W25Q64JV QSPI Test  \r\n");
  Console_Printf("==================================================\r\n");

  W25Q64_StatusTypeDef status = W25Q64_Init(&s_hFlash, &hqspi);
  if (status != W25Q64_OK)
  {
    Console_Printf("[ERROR] W25Q64_Init fallo: %s (Cod: 0x%02X)\r\n",
                   W25Q64_GetStatusString(status), (unsigned int)status);

    /* Intentar lectura cruda de JEDEC ID para diagnostico */
    W25Q64_JedecIdTypeDef rawId = {0};
    if (W25Q64_ReadJedecId(&s_hFlash, &rawId) == W25Q64_OK)
    {
      Console_Printf("[DIAG]  JEDEC ID leido: 0x%06lX (Mfg=0x%02X, Type=0x%02X, Cap=0x%02X)\r\n",
                     (unsigned long)rawId.rawId,
                     rawId.manufacturerId, rawId.memoryType, rawId.capacityId);
    }
    return;
  }

  Console_Printf("[OK]    W25Q64JV inicializada correctamente.\r\n");
  Console_Printf("        JEDEC ID : 0x%06lX (Mfg=0x%02X Winbond, Type=0x%02X, Cap=0x%02X = 8 MB)\r\n",
                 (unsigned long)s_hFlash.jedecId.rawId,
                 s_hFlash.jedecId.manufacturerId,
                 s_hFlash.jedecId.memoryType,
                 s_hFlash.jedecId.capacityId);

  Console_Printf("        Unique ID: %02X%02X%02X%02X-%02X%02X%02X%02X\r\n",
                 s_hFlash.uniqueId[0], s_hFlash.uniqueId[1],
                 s_hFlash.uniqueId[2], s_hFlash.uniqueId[3],
                 s_hFlash.uniqueId[4], s_hFlash.uniqueId[5],
                 s_hFlash.uniqueId[6], s_hFlash.uniqueId[7]);

  uint8_t sr1 = 0U, sr2 = 0U, sr3 = 0U;
  (void)W25Q64_ReadStatusReg(&s_hFlash, W25Q64_CMD_READ_STATUS_REG1, &sr1);
  (void)W25Q64_ReadStatusReg(&s_hFlash, W25Q64_CMD_READ_STATUS_REG2, &sr2);
  (void)W25Q64_ReadStatusReg(&s_hFlash, W25Q64_CMD_READ_STATUS_REG3, &sr3);
  Console_Printf("        Status   : SR1=0x%02X | SR2=0x%02X (QE=%u) | SR3=0x%02X\r\n",
                 sr1, sr2, s_hFlash.isQuadEnabled ? 1U : 0U, sr3);

  /* Lectura no destructiva de los primeros 16 bytes en modo Fast Read Quad I/O (0xEB) */
  uint8_t sample[16] = {0};
  status = W25Q64_ReadQuad(&s_hFlash, 0x000000U, sample, sizeof(sample));
  if (status == W25Q64_OK)
  {
    Console_Printf("[OK]    Lectura Quad I/O @ 0x000000 (16 B):\r\n        ");
    for (uint32_t i = 0U; i < sizeof(sample); i++)
    {
      Console_Printf("%02X ", sample[i]);
    }
    Console_Printf("\r\n");
  }
  else
  {
    Console_Printf("[ERROR] Lectura Quad I/O fallo: %s\r\n", W25Q64_GetStatusString(status));
  }
  Console_Printf("==================================================\r\n");
}
/* USER CODE END 4 */

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x0;
  MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
  MPU_InitStruct.SubRegionDisable = 0x87;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
