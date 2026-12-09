/**
 * @file    main.c
 * @brief   STM32F103C8 entry point: board bring-up and the bare-metal superloop.
 *
 * No RTOS. Two interrupt sources do real work:
 *   - SysTick (1 ms): increments the HAL tick (uwTick, 32-bit, read atomically).
 *   - USART1: moves bytes between the UART and the ring buffers.
 * Everything else runs in the superloop below, so application data needs no locking.
 *
 * Superloop (each pass is short and never blocks):
 *   1. drain received bytes into the command interpreter
 *   2. run the 10 ms control cycle when due (elapsed-time check, rollover safe)
 *   3. refresh the independent watchdog
 *   4. sleep until the next interrupt (__WFI); SysTick wakes the core every 1 ms
 */
#include "stm32f1xx_hal.h"

#include "app_config.h"
#include "charger_app.h"
#include "charger_hal.h"
#include "comms_uart.h"
#include "flash_storage.h"
#include "sensor_backend.h"

#define UART_BAUD            115200u
#define RX_CHUNK             16u
/* IWDG: LSI ~40 kHz / 32 = 1.25 kHz; 625 counts = ~500 ms (LSI tolerance 30-60 kHz,
 * so ~333-667 ms). The longest legitimate stall is a Flash page erase (< 40 ms). */
#define IWDG_PRESCALER       IWDG_PRESCALER_32
#define IWDG_RELOAD          625u

static charger_app_t      s_app;
static IWDG_HandleTypeDef s_iwdg;
static const char        *s_clock_name = "unknown";

void Error_Handler(void);

/* ------------------------------------------------------------------ port wiring */

static bool port_read_sensors(sensor_reading_t *out, bool contactor_on, uint8_t limit_a)
{
    const bool ok = sensor_sim_read(out, contactor_on, limit_a);
    if (charger_hal_estop_pressed()) {
        out->estop_active = true;   /* physical button ORed with the simulated e-stop */
    }
    return ok;
}

static void port_write(const char *s) { comms_uart_write(s); }

/* ------------------------------------------------------------------ clock */

/**
 * 72 MHz from the 8 MHz crystal (HSE x 9). If the crystal does not start, fall back to
 * 64 MHz from the internal RC (HSI/2 x 16) so the controller still comes up safely.
 */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
    osc.HSIState       = RCC_HSI_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLMUL     = RCC_PLL_MUL9;
    if (HAL_RCC_OscConfig(&osc) == HAL_OK) {
        s_clock_name = "HSE-72MHz";
    } else {
        osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
        osc.HSEState       = RCC_HSE_OFF;
        osc.HSIState       = RCC_HSI_ON;
        osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        osc.PLL.PLLState   = RCC_PLL_ON;
        osc.PLL.PLLSource  = RCC_PLLSOURCE_HSI_DIV2;
        osc.PLL.PLLMUL     = RCC_PLL_MUL16;
        if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
            Error_Handler();
        }
        s_clock_name = "HSI-64MHz";
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                         RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;   /* APB1 max 36 MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

static void watchdog_init(void)
{
    /* Keep the watchdog (and SysTick wake-ups) usable while debugging. */
    DBGMCU->CR |= DBGMCU_CR_DBG_IWDG_STOP | DBGMCU_CR_DBG_SLEEP;

    s_iwdg.Instance       = IWDG;
    s_iwdg.Init.Prescaler = IWDG_PRESCALER;
    s_iwdg.Init.Reload    = IWDG_RELOAD;
    if (HAL_IWDG_Init(&s_iwdg) != HAL_OK) {
        Error_Handler();
    }
}

/* ------------------------------------------------------------------ main */

int main(void)
{
    /* FR-06.2: contactor OFF before clocks, UART or any application code. */
    charger_hal_early_init();

    HAL_Init();                 /* SysTick 1 ms from the default 8 MHz HSI */
    SystemClock_Config();       /* HAL re-configures SysTick for the new clock */
    charger_hal_cycle_counter_init();

    if (!comms_uart_init(UART_BAUD)) {
        Error_Handler();
    }
    sensor_sim_init();

    const bool was_watchdog_reset = (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != 0u);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    static charger_port_t port;
    port.write               = port_write;
    port.set_contactor       = charger_hal_set_contactor;   /* single output owner */
    port.set_fault_indicator = charger_hal_set_fault_led;
    port.read_sensors        = port_read_sensors;
    port.sim_inject          = sensor_sim_inject;
    port.cycle_count         = charger_hal_cycle_count;
    port.cycles_per_us       = HAL_RCC_GetHCLKFreq() / 1000000u;
    port.storage             = flash_storage_get();

    comms_uart_write("\r\n");
    comms_uart_write("INFO clock=");
    comms_uart_write(s_clock_name);
    comms_uart_write(was_watchdog_reset ? " reset=watchdog\r\n" : " reset=normal\r\n");

    charger_app_init(&s_app, &port, HAL_GetTick());
    watchdog_init();

    for (;;) {
        uint8_t rx[RX_CHUNK];
        uint32_t n;
        while ((n = comms_uart_read(rx, sizeof rx)) > 0u) {
            for (uint32_t i = 0u; i < n; i++) {
                charger_app_rx_char(&s_app, (char)rx[i], HAL_GetTick());
            }
        }

        charger_app_poll(&s_app, HAL_GetTick());

        (void)HAL_IWDG_Refresh(&s_iwdg);
        __WFI();
    }
}

/* ------------------------------------------------------------------ fatal errors */

void Error_Handler(void)
{
    charger_hal_force_safe();   /* contactor OFF, fault LED ON */
    __disable_irq();
    for (;;) {
        /* Wait for the independent watchdog to reset the MCU (if it was started). */
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
    Error_Handler();
}
#endif
