/*
 * main.c - STM32F103C8 bring-up and the main loop.
 *
 * No RTOS. Only two interrupts do any work:
 *   SysTick  1 ms tick (HAL uwTick)
 *   USART1   moves bytes between the UART and the ring buffers
 * Everything else runs in the main loop, so the application data needs no locking.
 *
 * Each pass of the loop is short and never blocks:
 *   1. hand received bytes to the command interpreter
 *   2. run the 10 ms control cycle when it is due
 *   3. kick the independent watchdog
 *   4. sleep until the next interrupt (SysTick wakes us at least every 1 ms)
 */
#include "stm32f1xx_hal.h"

#include "charger_app.h"
#include "charger_hal.h"
#include "comms_uart.h"
#include "flash_storage.h"
#include "sensor_backend.h"

#define UART_BAUD   115200u
#define RX_CHUNK    16u

/* IWDG: LSI ~40 kHz / 32 = 1.25 kHz, 625 counts = ~500 ms. The LSI is only accurate
 * to 30..60 kHz, so the real timeout is 333..667 ms. The longest stall we cause on
 * purpose is a Flash page erase (< 40 ms), well inside that. */
#define IWDG_TIMEOUT_PRESCALER  IWDG_PRESCALER_32
#define IWDG_TIMEOUT_RELOAD     625u

static charger_app_t      app;
static IWDG_HandleTypeDef iwdg;
static const char        *clock_source = "unknown";

void Error_Handler(void);

/* The physical e-stop button is ORed with the simulated one. */
static bool read_sensors(sensor_reading_t *out, bool contactor_closed, uint8_t limit_a)
{
    const bool ok = sensor_sim_read(out, contactor_closed, limit_a);
    if (charger_hal_estop_pressed()) {
        out->estop_active = true;
    }
    return ok;
}

/*
 * 72 MHz from the 8 MHz crystal (HSE x 9). If the crystal does not start, fall back
 * to 64 MHz from the internal RC oscillator (HSI/2 x 16): slower and less accurate,
 * but the charger still comes up and can report the problem.
 */
static void clock_init(void)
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
        clock_source = "HSE-72MHz";
    } else {
        osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
        osc.HSEState            = RCC_HSE_OFF;
        osc.HSIState            = RCC_HSI_ON;
        osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
        osc.PLL.PLLState        = RCC_PLL_ON;
        osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI_DIV2;
        osc.PLL.PLLMUL          = RCC_PLL_MUL16;
        if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
            Error_Handler();
        }
        clock_source = "HSI-64MHz";
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                         RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV2;     /* APB1 is limited to 36 MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) != HAL_OK) {
        Error_Handler();
    }
}

static void watchdog_init(void)
{
    /* Freeze the watchdog while the core is halted by the debugger, and keep the
     * debug link alive through WFI. */
    DBGMCU->CR |= DBGMCU_CR_DBG_IWDG_STOP | DBGMCU_CR_DBG_SLEEP;

    iwdg.Instance       = IWDG;
    iwdg.Init.Prescaler = IWDG_TIMEOUT_PRESCALER;
    iwdg.Init.Reload    = IWDG_TIMEOUT_RELOAD;
    if (HAL_IWDG_Init(&iwdg) != HAL_OK) {
        Error_Handler();
    }
}

static void print_reset_info(void)
{
    const bool watchdog_reset = (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != 0u);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    comms_uart_write("\r\nINFO clock=");
    comms_uart_write(clock_source);
    comms_uart_write(watchdog_reset ? " reset=watchdog\r\n" : " reset=normal\r\n");
}

int main(void)
{
    /* Contactor open before anything else: clocks, UART, application. */
    charger_hal_early_init();

    HAL_Init();
    clock_init();
    charger_hal_cycle_counter_init();

    if (!comms_uart_init(UART_BAUD)) {
        Error_Handler();
    }
    sensor_sim_init();
    print_reset_info();

    static charger_port_t port;
    port.write         = comms_uart_write;
    port.set_contactor = charger_hal_set_contactor;
    port.set_fault_led = charger_hal_set_fault_led;
    port.read_sensors  = read_sensors;
    port.inject        = sensor_sim_inject;
    port.cycle_count   = charger_hal_cycle_count;
    port.cycles_per_us = HAL_RCC_GetHCLKFreq() / 1000000u;
    port.storage       = flash_storage_get();

    if (!charger_app_init(&app, &port, HAL_GetTick())) {
        Error_Handler();
    }
    watchdog_init();

    for (;;) {
        uint8_t rx[RX_CHUNK];
        uint32_t count;

        while ((count = comms_uart_read(rx, sizeof(rx))) > 0u) {
            for (uint32_t i = 0u; i < count; i++) {
                charger_app_rx_char(&app, (char)rx[i], HAL_GetTick());
            }
        }

        charger_app_poll(&app, HAL_GetTick());

        (void)HAL_IWDG_Refresh(&iwdg);
        __WFI();
    }
}

void Error_Handler(void)
{
    charger_hal_force_safe();
    __disable_irq();
    for (;;) {
        /* If the watchdog is running it resets us; otherwise stay here, outputs safe. */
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
