#include "fold_sequence.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "mcp23017_output.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include <mutex>

// ─── MCP23017 I2C CONFIGURATION ──────────────────────────────────────────────
// MCP23017 #1 - Solenoids 1-16
// MCP23017 #2 - Solenoids 17-18
// MCP23017 Register Definitions
#define MCP_IODIRA          0x00   // Direction register port A
#define MCP_IODIRB          0x01   // Direction register port B
#define MCP_GPIOA           0x12   // GPIO port A
#define MCP_GPIOB           0x13   // GPIO port B
#define MCP_OLATA           0x14   // Output latch port A
#define MCP_OLATB           0x15   // Output latch port B

// ESP32 I2C Pins
#define I2C_PORT            I2C_NUM_0

// ─── STEP INSTRUCTION TEXT ───────────────────────────────────────────────────
const char* FOLD_INSTRUCTIONS[FOLD_STEPS] = {
    "1. BAR RAISE",
    "2. INNER MARKER",
    "3. EXTEND TONGUE",
    "4. SET TONGUE LOCK",
    "5. ROTATE BAR",
    "6. SET ROTATE LOCK"
};

const char* UNFOLD_INSTRUCTIONS[UNFOLD_STEPS] = {
    "1. ROTATE BAR",
    "2. SET ROTATE LOCK",
    "3. RETRACT TONGUE",
    "4. SET TONGUE LOCK",
    "5. INNER MARKER",
    "6. BAR RAISE"
};

// ─── MODULE STATE VARIABLES ───────────────────────────────────────────────────
static ui::ActionSelection selection;
static std::mutex selectionMutex;
static bool vtConnected = false;
static bool liftSolenoidsEnabled = true;

// ─── PRIVATE HELPER FUNCTIONS ────────────────────────────────────────────────

// The caller holds MCP23017OutputLock while writing a group of registers.
static esp_err_t mcp23017_write(uint8_t address, uint8_t reg, uint8_t value)
{
    if ((MCP_GPIOA == reg) || (MCP_GPIOB == reg) || (MCP_OLATA == reg) || (MCP_OLATB == reg))
    {
        value = hardware::relay_output_byte(value);
    }
    return mcp23017_write_register_locked(address, reg, value);
}

// Convert solenoid state array to two bytes for MCP23017
// MCP23017 #1 handles solenoids 1-16 (two 8-bit ports)
// MCP23017 #2 handles solenoids 17-18 (first two bits of port A)
static esp_err_t write_all_off_locked()
{
    esp_err_t result = ESP_OK;
    const MCP23017RegisterWrite writes[] = {
        { MCP23017_1_ADDR, MCP_GPIOA, hardware::relay_output_byte(0) },
        { MCP23017_1_ADDR, MCP_GPIOB, hardware::relay_output_byte(0) },
        { MCP23017_2_ADDR, MCP_GPIOA, hardware::relay_output_byte(0) },
        { MCP23017_2_ADDR, MCP_GPIOB, hardware::relay_output_byte(0) }
    };
    for (const auto &write : writes)
    {
        const esp_err_t writeResult = mcp23017_write_register_locked(write.address, write.reg, write.value);
        if ((ESP_OK != writeResult) && (ESP_OK == result)) result = writeResult;
    }
    return result;
}

static esp_err_t apply_solenoid_states(const bool states[SOLENOID_COUNT])
{
    // Build port A byte for MCP23017 #1 (solenoids 1-8)
    uint8_t mcp1_portA = 0;
    for (int i = 0; i < 8; i++)
    {
        if (states[i]) mcp1_portA |= (1 << i);
    }

    // Build port B byte for MCP23017 #1 (solenoids 9-16)
    uint8_t mcp1_portB = 0;
    for (int i = 0; i < 8; i++)
    {
        if (states[i + 8]) mcp1_portB |= (1 << i);
    }

    // Build port A byte for MCP23017 #2 (solenoids 17-18)
    uint8_t mcp2_portA = 0;
    if (states[16]) mcp2_portA |= (1 << 0);  // Solenoid 17
    if (states[17]) mcp2_portA |= (1 << 1);  // Solenoid 18

    const MCP23017RegisterWrite writes[] = {
        { MCP23017_1_ADDR, MCP_GPIOA, hardware::relay_output_byte(mcp1_portA) },
        { MCP23017_1_ADDR, MCP_GPIOB, hardware::relay_output_byte(mcp1_portB) },
        { MCP23017_2_ADDR, MCP_GPIOA, hardware::relay_output_byte(mcp2_portA) }
    };
    MCP23017OutputLock lock;
    if (!lock.is_locked()) return ESP_ERR_INVALID_STATE;

    esp_err_t result = ESP_OK;
    for (const auto &write : writes)
    {
        result = mcp23017_write_register_locked(write.address, write.reg, write.value);
        if (ESP_OK != result)
        {
            write_all_off_locked();
            break;
        }
    }
    return result;
}

// ─── PUBLIC FUNCTIONS ─────────────────────────────────────────────────────────

esp_err_t fold_sequence_init()
{
    {
        std::lock_guard<std::mutex> lock(selectionMutex);
        selection.clear();
        vtConnected = false;
        liftSolenoidsEnabled = true;
    }
    mcp23017_output_init();

    // Initialize I2C bus
    i2c_config_t conf = {};
    conf.mode           = I2C_MODE_MASTER;
    conf.sda_io_num     = MCP23017_I2C_SDA_PIN;
    conf.scl_io_num     = MCP23017_I2C_SCL_PIN;
    conf.sda_pullup_en  = GPIO_PULLUP_ENABLE;
    conf.scl_pullup_en  = GPIO_PULLUP_ENABLE;
    conf.master.clk_speed = MCP23017_I2C_CLOCK_HZ;
    esp_err_t result = i2c_param_config(I2C_PORT, &conf);
    if (ESP_OK == result)
    {
        result = i2c_driver_install(I2C_PORT, I2C_MODE_MASTER, 0, 0, 0);
        if (ESP_ERR_INVALID_STATE == result) result = ESP_OK;
    }
    if (ESP_OK != result)
    {
        mcp23017_output_health().record_probe(0, false);
        mcp23017_output_health().record_probe(1, false);
        ESP_LOGE("ISO1200PT", "I2C setup failed; MCP23017 #1 at 0x20 and #2 at 0x21 are MISSING: %s",
                 esp_err_to_name(result));
        return result;
    }

    std::uint8_t registerValue = 0;
    const esp_err_t probeOne = mcp23017_read_register(MCP23017_1_ADDR, MCP_IODIRA, &registerValue);
    const esp_err_t probeTwo = mcp23017_read_register(MCP23017_2_ADDR, MCP_IODIRA, &registerValue);
    mcp23017_output_health().record_probe(0, ESP_OK == probeOne);
    mcp23017_output_health().record_probe(1, ESP_OK == probeTwo);
    ESP_LOGI("ISO1200PT", "MCP23017 #1 at 0x20: %s", ESP_OK == probeOne ? "FOUND" : "MISSING");
    ESP_LOGI("ISO1200PT", "MCP23017 #2 at 0x21: %s", ESP_OK == probeTwo ? "FOUND" : "MISSING");
    if (ESP_OK != probeOne)
    {
        ESP_LOGE("ISO1200PT", "MCP23017 #1 probe failed: %s; hydraulic outputs are locked.",
                 esp_err_to_name(probeOne));
    }
    if (ESP_OK != probeTwo)
    {
        ESP_LOGE("ISO1200PT", "MCP23017 #2 probe failed: %s; hydraulic outputs are locked.",
                 esp_err_to_name(probeTwo));
    }

    // Preload safe logical OFF values into the latches before configuring outputs.
    {
        MCP23017OutputLock lock;
        if (!lock.is_locked()) return ESP_ERR_INVALID_STATE;
        if (ESP_OK == probeOne)
        {
            result = mcp23017_write(MCP23017_1_ADDR, MCP_OLATA, 0x00);
            if (ESP_OK == result) result = mcp23017_write(MCP23017_1_ADDR, MCP_OLATB, 0x00);
        }
        if (ESP_OK == probeTwo)
        {
            const esp_err_t portAResult = mcp23017_write(MCP23017_2_ADDR, MCP_OLATA, 0x00);
            const esp_err_t portBResult = mcp23017_write(MCP23017_2_ADDR, MCP_OLATB, 0x00);
            if (ESP_OK == result) result = portAResult;
            if ((ESP_OK == result) && (ESP_OK != portBResult)) result = portBResult;
        }
    }
    if ((ESP_OK != result) || mcp23017_output_health().has_fault())
    {
        return (ESP_OK == result) ? ESP_FAIL : result;
    }

    // Only configure outputs after both chips responded and their latches are safe.
    {
        MCP23017OutputLock lock;
        if (!lock.is_locked()) return ESP_ERR_INVALID_STATE;
        result = mcp23017_write(MCP23017_1_ADDR, MCP_IODIRA, 0x00);
        if (ESP_OK == result) result = mcp23017_write(MCP23017_1_ADDR, MCP_IODIRB, 0x00);
        if (ESP_OK == result) result = mcp23017_write(MCP23017_2_ADDR, MCP_IODIRA, 0x00);
        if (ESP_OK == result) result = mcp23017_write(MCP23017_2_ADDR, MCP_IODIRB, 0x00);
    }
    if (ESP_OK != result) return result;
    result = fold_sequence_all_off();
    if (ESP_OK != result) return result;

    return ESP_OK;
}

SequenceState fold_sequence_get_state()
{
    const auto state = fold_sequence_selection();
    if (state.active_index() == 0) return SequenceState::IDLE;
    if (state.active_group() == ui::ActionGroup::Fold) return SequenceState::FOLD_ACTIVE;
    if (state.active_group() == ui::ActionGroup::Unfold) return SequenceState::UNFOLD_ACTIVE;
    return SequenceState::IDLE;
}

static esp_err_t write_selection_locked()
{
    MCP23017OutputLock lock;
    if (!lock.is_locked()) return ESP_ERR_INVALID_STATE;
    return write_all_off_locked();
}

static esp_err_t replace_selection_locked(const ui::ActionSelection &next)
{
    esp_err_t result = write_selection_locked();
    selection.clear();
    if (ESP_OK != result) return result;
    if (next.active_index())
    {
        const auto function = next.function();
        if ((hydraulic::Function::LimitedLift != function) &&
            (hydraulic::Function::FullLift != function))
        {
            liftSolenoidsEnabled = true;
        }
        bool states[SOLENOID_COUNT] = {};
        uint32_t outputs = next.outputs();
        if (!liftSolenoidsEnabled)
        {
            outputs &= ~(hydraulic::solenoid(2) | hydraulic::solenoid(4));
        }
        for (unsigned i = 0; i < SOLENOID_COUNT; ++i) states[i] = (outputs & (uint32_t{1} << i)) != 0;
        result = apply_solenoid_states(states);
        if (ESP_OK == result) selection = next;
    }
    else
    {
        liftSolenoidsEnabled = true;
    }
    return result;
}

ui::ActionSelection fold_sequence_selection()
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    return selection;
}

static esp_err_t press_action(ui::ActionGroup group, uint8_t index)
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    if (!vtConnected || mcp23017_output_health().has_fault()) return ESP_ERR_INVALID_STATE;
    auto next = selection;
    if (ui::ActionSelection::Result::Ignored == next.press(group, index)) return ESP_ERR_INVALID_ARG;
    return replace_selection_locked(next);
}

esp_err_t fold_sequence_cancel()
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    if (mcp23017_output_health().has_fault())
    {
        ui::ActionSelection empty;
        return replace_selection_locked(empty);
    }
    auto next = selection;
    next.leave_page();
    if (next.active_index() == selection.active_index()) return ESP_OK;
    return replace_selection_locked(next);
}

esp_err_t fold_sequence_safety_clear()
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    ui::ActionSelection empty;
    return replace_selection_locked(empty);
}

esp_err_t fold_sequence_set_vt_connected(bool connected)
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    vtConnected = connected;
    if (connected) return ESP_OK;
    ui::ActionSelection empty;
    return replace_selection_locked(empty);
}

void fold_sequence_prepare_lift_solenoids(bool enabled)
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    liftSolenoidsEnabled = enabled;
}

esp_err_t fold_sequence_set_lift_solenoids_enabled(bool enabled)
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    liftSolenoidsEnabled = enabled;
    const auto function = selection.function();
    if ((hydraulic::Function::LimitedLift != function) &&
        (hydraulic::Function::FullLift != function))
    {
        return ESP_OK;
    }

    if (!vtConnected || mcp23017_output_health().has_fault())
    {
        selection.clear();
        const esp_err_t result = write_selection_locked();
        return ESP_OK == result ? ESP_ERR_INVALID_STATE : result;
    }

    bool states[SOLENOID_COUNT] = {};
    std::uint32_t outputs = selection.outputs();
    if (!liftSolenoidsEnabled)
    {
        outputs &= ~(hydraulic::solenoid(2) | hydraulic::solenoid(4));
    }
    for (unsigned i = 0; i < SOLENOID_COUNT; ++i)
    {
        states[i] = (outputs & (std::uint32_t{1} << i)) != 0;
    }
    const esp_err_t result = apply_solenoid_states(states);
    if (ESP_OK != result) selection.clear();
    return result;
}

esp_err_t fold_sequence_activate_fold_action(uint8_t actionIndex)
{
    return press_action(ui::ActionGroup::Fold, actionIndex);
}

esp_err_t fold_sequence_activate_unfold_action(uint8_t actionIndex)
{
    return press_action(ui::ActionGroup::Unfold, actionIndex);
}

uint8_t fold_sequence_get_active_action()
{
    const auto state = fold_sequence_selection();
    return state.active_index();
}

esp_err_t fold_sequence_apply_current_step()
{
    std::lock_guard<std::mutex> lock(selectionMutex);
    if (!vtConnected || mcp23017_output_health().has_fault())
    {
        selection.clear();
        const esp_err_t result = write_selection_locked();
        return ESP_OK == result ? ESP_ERR_INVALID_STATE : result;
    }
    if (!selection.active_index()) return ESP_OK;
    bool states[SOLENOID_COUNT] = {};
    std::uint32_t outputs = selection.outputs();
    const auto function = selection.function();
    if (!liftSolenoidsEnabled &&
        ((hydraulic::Function::LimitedLift == function) ||
         (hydraulic::Function::FullLift == function)))
    {
        outputs &= ~(hydraulic::solenoid(2) | hydraulic::solenoid(4));
    }
    for (unsigned i = 0; i < SOLENOID_COUNT; ++i) states[i] = (outputs & (uint32_t{1} << i)) != 0;
    const esp_err_t result = apply_solenoid_states(states);
    if (ESP_OK != result) selection.clear();
    return result;
}

esp_err_t fold_sequence_all_off()
{
    return fold_sequence_safety_clear();
}

const char* fold_sequence_get_instruction()
{
    const auto state = fold_sequence_selection();
    if (!state.active_index()) return "SELECT FOLD OR UNFOLD";
    if (state.active_group() == ui::ActionGroup::Fold) return FOLD_INSTRUCTIONS[state.active_index() - 1];
    if (state.active_group() == ui::ActionGroup::Unfold) return UNFOLD_INSTRUCTIONS[state.active_index() - 1];
    return "SELECT FOLD OR UNFOLD";
}