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
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "bsp_includes.h"
#include "modbus_device.h"
#include "modbus_test.h"
#include "modbus_wdg.h"
#if BSP_MB_SCHED_TEST
#include "modbus_stage5.h"
#endif
#if BSP_MB_P6_TEST
#include "modbus_stage6.h"
#endif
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
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
 * @brief  The application entry point.
 * @retval int
 */
int main(void) {
    /* USER CODE BEGIN 1 */

    /* USER CODE END 1 */

    /* MCU Configuration--------------------------------------------------------*/

    /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
    LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_AFIO);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_PWR);

#if BSP_MODBUS_ENABLE
    /* Snapshot the reset cause and clear RMVF before anything else runs. */
    MbWdg_LatchResetCause();
#endif

    /* System interrupt init*/
    NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);

    /* SysTick_IRQn interrupt configuration */
    NVIC_SetPriority(SysTick_IRQn, NVIC_EncodePriority(NVIC_GetPriorityGrouping(), 15, 0));

    /* CubeMX 默认的 DisableRemap_SWJ 会同时关闭 JTAG-DP 与 SW-DP，
       程序一旦运行 SWD 调试/下载口即断开。PB10/PB11 不属于 SWJ 引脚，
       改为 NOJTAG 保留 SW-DP，二者无冲突。 */
    /** NOJTAG: JTAG-DP Disabled and SW-DP Enabled
     */
    LL_GPIO_AF_Remap_SWJ_NOJTAG();

    /* USER CODE BEGIN Init */

    /* USER CODE END Init */

    /* Configure the system clock */
    SystemClock_Config();

    /* USER CODE BEGIN SysInit */

    /* USER CODE END SysInit */

    /* Initialize all configured peripherals */
    MX_GPIO_Init();
    /* USER CODE BEGIN 2 */

    /* 1. 统一时间基准：SysTick 1ms 心跳 + DWT 微秒计时 */
    Timebase_Init();

    /* 2. 按键（裸机 MultiButton），驱动内部完成 GPIO 初始化 */
    KEY_Init();

    /* 3. OLED 初始化：总线与引脚配置在 bsp_i2c.c 中统一完成 */
    Delay_ms(100); /* 上电稳定后再发 OLED 初始化命令 */
    OLED_Init(&g_oled);
    OLED_Clear(&g_oled);

    /* 4. AT24xx 初始化：与 OLED 共用同一条 IIC 总线，检测结果存于 g_at24xx_online */
    (void)AT24XX_PortInit();

    /* 5. 测试模块：上电自测（OLED + EEPROM 读写）后进入交互测试主界面 */
#if BSP_MODBUS_ENABLE
#if BSP_MODBUS_MASTER_TEST
#if BSP_MB_P6_TEST
    Mb6_Init();
#elif BSP_MB_SCHED_TEST
    Mb5_Init();
#else
    OLED_ShowString(&g_oled, 0, 0, "MODBUS MASTER", OLED_8X16);
    OLED_Update(&g_oled);
    MbTest_Init();
#endif
#else
    OLED_ShowString(&g_oled, 0, 0, "MODBUS RTU", OLED_8X16);
    OLED_ShowString(&g_oled, 0, 16, "115200 8E1", OLED_8X16);
    OLED_Update(&g_oled);
    MbApp_Init();
#endif
#else
    AppTest_Init();
#endif

#if BSP_MODBUS_ENABLE && BSP_MB_IWDG_ENABLE
    /* 1.4 s nominal. DBGMCU freezes the IWDG while SWD halts the core. */
    (void)MbWdg_Start(1400u);
    MbWdg_PublishResetStats();
#endif

    /* USER CODE END 2 */

    /* Infinite loop */
    /* USER CODE BEGIN WHILE */
    while (1) {
        /* USER CODE END WHILE */

        /* USER CODE BEGIN 3 */
#if BSP_MODBUS_ENABLE
#if BSP_MODBUS_MASTER_TEST
#if BSP_MB_P6_TEST
        Mb6_Poll();
#elif BSP_MB_SCHED_TEST
        Mb5_Poll();
#else
        MbTest_Poll();
#endif
#else
        MbApp_Poll();
#endif
#if BSP_MB_IWDG_ENABLE
        MbWdg_Feed();
#endif
#else
        AppTest_Task(); /* 测试任务：按键扫描、事件处理、运行指示（内部按毫秒计时，非阻塞） */
#endif
    }
    /* USER CODE END 3 */
}

/**
 * @brief System Clock Configuration
 * @retval None
 */
void SystemClock_Config(void) {
    LL_FLASH_SetLatency(LL_FLASH_LATENCY_2);
    while (LL_FLASH_GetLatency() != LL_FLASH_LATENCY_2) {
    }
    LL_RCC_HSE_Enable();

    /* Wait till HSE is ready */
    while (LL_RCC_HSE_IsReady() != 1) {
    }
    LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSE_DIV_1, LL_RCC_PLL_MUL_9);
    LL_RCC_PLL_Enable();

    /* Wait till PLL is ready */
    while (LL_RCC_PLL_IsReady() != 1) {
    }
    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_2);
    LL_RCC_SetAPB2Prescaler(LL_RCC_APB2_DIV_1);
    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);

    /* Wait till System clock is ready */
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL) {
    }
    LL_Init1msTick(72000000);
    LL_SetSystemCoreClock(72000000);
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
 * @brief  This function is executed in case of error occurrence.
 * @retval None
 */
void Error_Handler(void) {
    /* USER CODE BEGIN Error_Handler_Debug */
    /* User can add his own implementation to report the HAL error return state */
    __disable_irq();
    while (1) {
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
void assert_failed(uint8_t *file, uint32_t line) {
    /* USER CODE BEGIN 6 */
    /* User can add his own implementation to report the file name and line number,
       ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
    /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
