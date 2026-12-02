#pragma once

#include <cstdint>
#include <array>
#include "esp_err.h"
#include "ui_state.h"

// ─── SOLENOID PIN DEFINITIONS ────────────────────────────────────────────────
// These map solenoid tag numbers to MCP23017 output pins
// MCP23017 #1 handles solenoids 1-16 (GPA0-GPB7)
// MCP23017 #2 handles solenoids 17-18 (GPA0-GPA1)

#define SOL_1    0    // MCP23017 #1 - GPA0 - Wing Lift
#define SOL_2    1    // MCP23017 #1 - GPA1 - Raise/Lower
#define SOL_3    2    // MCP23017 #1 - GPA2 - Raise/Lower
#define SOL_4    3    // MCP23017 #1 - GPA3 - Raise/Lower
#define SOL_5    4    // MCP23017 #1 - GPA4 - Pivot/Latch
#define SOL_6    5    // MCP23017 #1 - GPA5 - Pivot/Latch
#define SOL_7    6    // MCP23017 #1 - GPA6 - Pivot/Latch
#define SOL_8    7    // MCP23017 #1 - GPA7 - Pivot/Latch
#define SOL_9    8    // MCP23017 #1 - GPB0 - Pivot/Latch
#define SOL_10   9    // MCP23017 #1 - GPB1 - Hitch Extend/Latch
#define SOL_11   10   // MCP23017 #1 - GPB2 - Hitch Extend/Latch
#define SOL_12   11   // MCP23017 #1 - GPB3 - Hitch Extend/Latch
#define SOL_13   12   // MCP23017 #1 - GPB4 - Hitch Extend/Latch
#define SOL_14   13   // MCP23017 #1 - GPB5 - Hitch Extend/Latch
#define SOL_15   14   // MCP23017 #1 - GPB6 - Inner/Outer Marker
#define SOL_16   15   // MCP23017 #1 - GPB7 - Inner/Outer Marker
#define SOL_17   16   // MCP23017 #2 - GPA0 - Inner/Outer Marker
#define SOL_18   17   // MCP23017 #2 - GPA1 - Inner/Outer Marker

// Total solenoid count
#define SOLENOID_COUNT  18

// ─── SEQUENCE DEFINITIONS ────────────────────────────────────────────────────
// Number of steps in each sequence
#define FOLD_STEPS      6
#define UNFOLD_STEPS    6

// ─── STEP INSTRUCTIONS ───────────────────────────────────────────────────────
// Text displayed on InCommand screen for each step
extern const char* FOLD_INSTRUCTIONS[FOLD_STEPS];
extern const char* UNFOLD_INSTRUCTIONS[UNFOLD_STEPS];

// ─── SEQUENCE STATE TRACKING ─────────────────────────────────────────────────
enum class SequenceState
{
    IDLE,           // No sequence active
    FOLD_ACTIVE,    // Fold sequence in progress
    UNFOLD_ACTIVE,  // Unfold sequence in progress
    COMPLETE        // Sequence just completed
};

// ─── FUNCTION DECLARATIONS ───────────────────────────────────────────────────

// Initialize fold sequence module
esp_err_t fold_sequence_init();

// Get current sequence state
SequenceState fold_sequence_get_state();

// Release a non-latched action when leaving a page.
esp_err_t fold_sequence_cancel();

// Clear all state and outputs, including latched lifts, for a safety event.
esp_err_t fold_sequence_safety_clear();

// Gate actions on the most recently observed VT connection state.
esp_err_t fold_sequence_set_vt_connected(bool connected);

// Set the lift valves before selecting a lift without writing current outputs.
void fold_sequence_prepare_lift_solenoids(bool enabled);
// Update the active lift valves through the normal guarded output writer.
esp_err_t fold_sequence_set_lift_solenoids_enabled(bool enabled);

// Snapshot of the single selection used for outputs and button visuals.
ui::ActionSelection fold_sequence_selection();

// Apply solenoid states for current step
esp_err_t fold_sequence_apply_current_step();

// Activate a specific fold action (1-based: 1..6). De-energizes all outputs before applying states.
esp_err_t fold_sequence_activate_fold_action(uint8_t actionIndex);

// Activate a specific unfold action (1-based: 1..6). De-energizes all outputs before applying states.
esp_err_t fold_sequence_activate_unfold_action(uint8_t actionIndex);

// Get active action number (0 = none, 1..6 = active action)
uint8_t fold_sequence_get_active_action();

// De-energize all solenoids immediately
esp_err_t fold_sequence_all_off();

// Get instruction text for current step
const char* fold_sequence_get_instruction();