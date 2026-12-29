// Board entry point for the Guition JC1060P470C_I_W_Y (ESP32-P4, 7" screen):
// radio off, display, touch and camera up, then the shared UI (../../src/app).
#include "board.h"
extern "C" {
#include "bus_timeout.h"
}
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/usb_serial_jtag_ll.h"
#include "hal/wdt_hal.h"
#include "soc/lp_system_reg.h"
#include "soc/rtc.h"
#include "ui.h"
#include "word_reader.h"

static i2c_master_bus_handle_t i2c;
i2c_master_bus_handle_t board_i2c(void) { return i2c; }

// The board carries an ESP32-C6 for Wi-Fi and Bluetooth. Its enable line is
// pulled up, so it starts with the board: this is the first thing done, and
// the pad keeps its level through restarts, until the power goes.
static void radio_off() {
    gpio_config_t c = {};
    c.pin_bit_mask = 1ULL << PIN_C6_EN;
    c.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&c));
    ESP_ERROR_CHECK(gpio_set_level(gpio_num_t(PIN_C6_EN), 0));
    ESP_ERROR_CHECK(gpio_hold_en(gpio_num_t(PIN_C6_EN)));
}

// The ROM's download mode, as if BOOT had been held: the USB port is a serial
// port for a flasher again. esp_restart() is not enough: it resets the CPUs only,
// and the ROM then finds the USB block as this firmware left it. The whole chip is
// reset instead. FORCE_DOWNLOAD_BOOT outlives that, until a flasher clears it or
// the power goes. Reached from Home only: no seed is loaded.
void platform_reboot_to_bootloader() {
    REG_SET_BIT(LP_SYSTEM_REG_SYS_CTRL_REG, LP_SYSTEM_REG_FORCE_DOWNLOAD_BOOT);
    // Should turning the panel off ever hang, the watchdog does the same reset.
    wdt_hal_context_t wdt;
    wdt_hal_init(&wdt, WDT_RWDT, 0, false);
    wdt_hal_write_protect_disable(&wdt);
    wdt_hal_config_stage(&wdt, WDT_STAGE0, 3 * rtc_clk_slow_freq_get_hz(), WDT_STAGE_ACTION_RESET_SYSTEM);
    wdt_hal_enable(&wdt);
    wdt_hal_write_protect_enable(&wdt);
    display_off();
    wdt_hal_write_protect_disable(&wdt);
    wdt_hal_disable(&wdt);
    wdt_hal_write_protect_enable(&wdt);
    usb_serial_jtag_ll_phy_enable_pad(true);   // in case the reset spares the USB block
    esp_rom_software_reset_system();
    for (;;) {}
}

// Half of reading a word runs on the other core (word_reader.h).
static void (*par_fn)(void *);
static void *par_arg;
static SemaphoreHandle_t par_go, par_done;

static void par_task(void *) {
    for (;;) {
        xSemaphoreTake(par_go, portMAX_DELAY);
        par_fn(par_arg);
        xSemaphoreGive(par_done);
    }
}

void platform_parallel(void (*fn)(void *), void *a, void *b) {
    par_fn = fn;
    par_arg = a;
    xSemaphoreGive(par_go);
    fn(b);
    xSemaphoreTake(par_done, portMAX_DELAY);
}

static void ui_task(void *) {
    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return uint32_t(esp_timer_get_time() / 1000); });
    display_init();
    touch_init();
    camera_init();
    ui_build();
    for (;;) {
        uint32_t wait = lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(LV_CLAMP(1, wait, 5)));
    }
}

extern "C" void app_main() {
    bus_timeout_disable();
    radio_off();
#if CONFIG_GOLDFISH_USB_OFF
    // JTAG on the USB port can read RAM: gone before there is a seed to read.
    usb_serial_jtag_ll_phy_enable_pad(false);
#endif

    i2c_master_bus_config_t bus = {};
    bus.i2c_port = 1;
    bus.sda_io_num = gpio_num_t(PIN_I2C_SDA);
    bus.scl_io_num = gpio_num_t(PIN_I2C_SCL);
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &i2c));

    par_go = xSemaphoreCreateBinary();
    par_done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(par_go && par_done ? ESP_OK : ESP_ERR_NO_MEM);
    // Internal RAM for both stacks: they hold secrets. libwally's go deep.
    bool ok = xTaskCreatePinnedToCore(par_task, "par", 8 * 1024, nullptr, 4, nullptr, 1) == pdPASS &&
              xTaskCreatePinnedToCore(ui_task, "ui", 32 * 1024, nullptr, 4, nullptr, 0) == pdPASS;
    ESP_ERROR_CHECK(ok ? ESP_OK : ESP_ERR_NO_MEM);
}
