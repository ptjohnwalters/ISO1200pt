#include "mcp2515_listen.hpp"

#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <cstring>

namespace
{
constexpr char TAG[] = "ISO1200PT_MCP2515";
constexpr TickType_t SPI_TIMEOUT = pdMS_TO_TICKS(100);

class ESP32SPI
{
public:
    explicit ESP32SPI(spi_device_handle_t device) : device(device) {}

    bool transfer(const std::uint8_t *tx, std::uint8_t *rx, std::size_t length)
    {
        // These remain valid if a queued transaction times out and app_main returns.
        static spi_transaction_t transaction = {};
        static std::uint8_t txBuffer[16];
        static std::uint8_t rxBuffer[16];
        std::memcpy(txBuffer, tx, length);
        std::memset(rxBuffer, 0, length);
        transaction.length = length * 8;
        transaction.tx_buffer = txBuffer;
        transaction.rx_buffer = rxBuffer;
        esp_err_t result = spi_device_queue_trans(device, &transaction, SPI_TIMEOUT);
        if (result == ESP_OK)
        {
            spi_transaction_t *completed = nullptr;
            result = spi_device_get_trans_result(device, &completed, SPI_TIMEOUT);
        }
        if (result != ESP_OK)
        {
            ESP_LOGE(TAG, "MCP2515 SPI transfer failed: %s", esp_err_to_name(result));
            return false;
        }
        if (rx != nullptr) std::memcpy(rx, rxBuffer, length);
        return true;
    }

    std::uint32_t milliseconds() const { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); }
    void delay_tick() const { vTaskDelay(1); }

private:
    spi_device_handle_t device;
};
}

extern "C" void app_main()
{
    ESP_LOGI(TAG, "Listen-only CAN diagnostic (ENABLE_TX=0); planter controls disabled");
    spi_bus_config_t bus = {};
    bus.mosi_io_num = 23;
    bus.miso_io_num = 19;
    bus.sclk_io_num = 18;
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = 16;
    esp_err_t result = spi_bus_initialize(VSPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (result != ESP_OK)
    {
        ESP_LOGE(TAG, "SPI bus initialization failed: %s", esp_err_to_name(result));
        return;
    }

    spi_device_interface_config_t config = {};
    config.clock_speed_hz = 1000000;
    config.mode = 0;
    config.spics_io_num = 5;
    config.queue_size = 1;
    spi_device_handle_t device = nullptr;
    result = spi_bus_add_device(VSPI_HOST, &config, &device);
    if (result != ESP_OK)
    {
        ESP_LOGE(TAG, "SPI device initialization failed: %s", esp_err_to_name(result));
        return;
    }

    ESP32SPI spi(device);
    MCP2515Listen<ESP32SPI> can(spi);
    if (!can.initialize())
    {
        ESP_LOGE(TAG, "MCP2515 initialization failed; stopping");
        return;
    }
    ESP_LOGI(TAG, "MCP2515 listening; polling receive buffers without INT");
    for (;;)
    {
        if (!can.poll())
        {
            ESP_LOGE(TAG, "MCP2515 receive failed; stopping");
            return;
        }
        vTaskDelay(1);
    }
}
