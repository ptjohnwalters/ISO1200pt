#include "frame_height_sensor.h"

#include "driver/adc.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fold_sequence.h"
#include "mcp23017_output.h"

#include <mutex>

namespace
{
constexpr gpio_num_t FRAME_SENSOR_GPIO = GPIO_NUM_32;
constexpr adc1_channel_t FRAME_SENSOR_CHANNEL = ADC1_CHANNEL_4;
constexpr adc_atten_t FRAME_SENSOR_ATTENUATION = ADC_ATTEN_DB_11;
constexpr adc_bits_width_t FRAME_SENSOR_WIDTH = ADC_WIDTH_BIT_12;
constexpr std::uint32_t FRAME_SENSOR_SAMPLE_COUNT = 64;
constexpr TickType_t FRAME_SENSOR_PERIOD = pdMS_TO_TICKS(20);
constexpr const char *TAG = "FRAME_SENSOR";

std::mutex sensorMutex;
frame_lift::Controller controller;
TaskHandle_t sensorTaskHandle = nullptr;

std::uint64_t now_ms()
{
    return static_cast<std::uint64_t>(esp_timer_get_time() / 1000);
}

void clear_outputs_for_fault()
{
    const esp_err_t result = fold_sequence_safety_clear();
    if (ESP_OK != result)
    {
        ESP_LOGE(TAG, "Failed to clear hydraulic outputs after frame sensor fault: %s",
                 esp_err_to_name(result));
    }
}

void sample_failed()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    if (controller.check_stale(now_ms()))
    {
        clear_outputs_for_fault();
    }
}

void frame_sensor_task(void *)
{
    TickType_t wakeTime = xTaskGetTickCount();
    while (true)
    {
        std::uint32_t total = 0;
        bool sampleSucceeded = true;
        for (std::uint32_t i = 0; i < FRAME_SENSOR_SAMPLE_COUNT; ++i)
        {
            const int rawCount = adc1_get_raw(FRAME_SENSOR_CHANNEL);
            if ((rawCount < 0) || (rawCount > frame_lift::ADC_FULL_SCALE))
            {
                sampleSucceeded = false;
                break;
            }
            total += static_cast<std::uint32_t>(rawCount);
        }

        if (sampleSucceeded)
        {
            const std::uint16_t average = static_cast<std::uint16_t>(
                (total + (FRAME_SENSOR_SAMPLE_COUNT / 2)) / FRAME_SENSOR_SAMPLE_COUNT);
            std::lock_guard<std::mutex> lock(sensorMutex);
            const auto before = controller.status();
            const bool faultRaised = controller.sample(average, now_ms());
            const auto after = controller.status();
            if (faultRaised)
            {
                clear_outputs_for_fault();
                ESP_LOGE(TAG, "Frame sensor count remained outside the valid range; hydraulics locked.");
            }
            else if (before.cutoff != after.cutoff)
            {
                const esp_err_t result = fold_sequence_set_lift_cutoff(after.cutoff);
                if (ESP_OK != result)
                {
                    ESP_LOGE(TAG, "Failed to apply frame lift cutoff: %s", esp_err_to_name(result));
                }
            }
        }
        else
        {
            sample_failed();
        }

        vTaskDelayUntil(&wakeTime, FRAME_SENSOR_PERIOD);
    }
}
} // namespace

namespace frame_height_sensor
{
esp_err_t start()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    if (nullptr != sensorTaskHandle) return ESP_OK;

    controller.start(now_ms());
    esp_err_t result = adc1_config_width(FRAME_SENSOR_WIDTH);
    if (ESP_OK == result)
    {
        result = adc1_config_channel_atten(FRAME_SENSOR_CHANNEL, FRAME_SENSOR_ATTENUATION);
    }
    if (ESP_OK != result)
    {
        controller.force_fault();
        clear_outputs_for_fault();
        ESP_LOGE(TAG, "Could not configure raw ADC input GPIO%d: %s",
                 static_cast<int>(FRAME_SENSOR_GPIO), esp_err_to_name(result));
        return result;
    }

    if (pdPASS != xTaskCreate(frame_sensor_task, "frame_sensor", 4096, nullptr, 4, &sensorTaskHandle))
    {
        controller.force_fault();
        clear_outputs_for_fault();
        sensorTaskHandle = nullptr;
        ESP_LOGE(TAG, "Could not start frame sensor task; hydraulics locked.");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Raw ADC frame sensor started on GPIO%d / ADC1 channel %d",
             static_cast<int>(FRAME_SENSOR_GPIO), static_cast<int>(FRAME_SENSOR_CHANNEL));
    return ESP_OK;
}

frame_lift::Status status()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    return controller.status();
}

bool acknowledge_fault()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    if (controller.check_stale(now_ms()))
    {
        clear_outputs_for_fault();
        ESP_LOGE(TAG, "Frame sensor sample is stale; hydraulics remain locked.");
    }
    return controller.acknowledge_fault();
}

frame_lift::ArmResult arm(frame_lift::Mode mode, const calibration::Points &points)
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    const auto result = controller.arm(mode, points, now_ms());
    if (frame_lift::ArmResult::Armed == result)
    {
        const esp_err_t writeResult = fold_sequence_set_lift_cutoff(controller.status().cutoff);
        if (ESP_OK != writeResult)
        {
            ESP_LOGE(TAG, "Could not stage frame lift cutoff before selection: %s",
                     esp_err_to_name(writeResult));
        }
    }
    return result;
}

void disarm()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    controller.disarm();
    const esp_err_t result = fold_sequence_set_lift_cutoff(false);
    if (ESP_OK != result && !mcp23017_output_health().has_fault())
    {
        ESP_LOGE(TAG, "Could not clear frame lift cutoff state: %s", esp_err_to_name(result));
    }
}

void check_stale()
{
    std::lock_guard<std::mutex> lock(sensorMutex);
    if (controller.check_stale(now_ms()))
    {
        clear_outputs_for_fault();
        ESP_LOGE(TAG, "Frame sensor sample is stale; hydraulics locked.");
    }
}
} // namespace frame_height_sensor
