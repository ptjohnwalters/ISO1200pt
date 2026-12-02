#include "fold_sequence.h"
#include "mcp23017_output.h"
#include "plant_control.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; std::abort(); \
} } while (false)

namespace
{
hardware::OutputBoardHealth health;
std::array<std::uint8_t, 3> ports{};
int energizingWritesBeforeFailure = -1;
std::vector<std::uint32_t> outputHistory;

std::uint32_t output_mask()
{
    return ports[0] | (std::uint32_t{ports[1]} << 8) | (std::uint32_t{ports[2]} << 16);
}

std::uint32_t mask(std::initializer_list<unsigned> numbers)
{
    std::uint32_t result = 0;
    for (unsigned number : numbers)
    {
        CHECK(number >= 1 && number <= 18);
        result |= std::uint32_t{1} << (number - 1);
    }
    return result;
}

esp_err_t press(ui::ActionGroup group, unsigned index)
{
    return group == ui::ActionGroup::Fold
        ? fold_sequence_activate_fold_action(index)
        : fold_sequence_activate_unfold_action(index);
}

void check_selection(ui::ActionGroup group, unsigned index, std::uint32_t expected)
{
    const auto selection = fold_sequence_selection();
    CHECK(selection.is_lit(group, index));
    CHECK(selection.outputs() == expected);
    CHECK(output_mask() == expected);
    for (auto screen : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
    {
        for (unsigned button = 1; button <= ui::ACTION_COUNT; ++button)
        {
            const bool active = screen == group && button == index;
            CHECK(selection.is_lit(screen, button) == active);
            const auto colours = ui::colours_for(selection.style(screen, button));
            CHECK(colours.background == (active ? ui::COLOUR_GREEN : ui::COLOUR_SILVER));
            CHECK(colours.text == (active ? ui::COLOUR_WHITE : ui::COLOUR_BLACK));
        }
    }
}

const char *function_name(hydraulic::Function function)
{
    switch (function)
    {
        case hydraulic::Function::None: return "NONE";
        case hydraulic::Function::Rotate: return "ROTATE";
        case hydraulic::Function::RotateLock: return "ROTATE LOCK";
        case hydraulic::Function::Tongue: return "TONGUE";
        case hydraulic::Function::TongueLock: return "SET TONGUE LOCK";
        case hydraulic::Function::Inner: return "INNER";
        case hydraulic::Function::LimitedLift: return "LIMITED LIFT";
        case hydraulic::Function::FullLift: return "FULL LIFT";
    }
    std::abort();
}

void dump_row(const char *screen, unsigned index)
{
    std::cout << screen << ',' << index << ',' << output_mask() << ','
              << function_name(fold_sequence_selection().function()) << '\n';
}

void dump()
{
    CHECK(ESP_OK == fold_sequence_init());
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));
    for (auto group : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
    {
        for (unsigned index = 1; index <= ui::ACTION_COUNT; ++index)
        {
            CHECK(ESP_OK == press(group, index));
            dump_row(group == ui::ActionGroup::Unfold ? "UNFOLD" : "FOLD", index);
        }
    }
    std::cout << "PLANT,1," << hydraulic::PLANT_OUTPUTS[0] << ",LIFT\n";
    std::cout << "PLANT,1," << hydraulic::PLANT_OUTPUTS[1] << ",LIFT\n";
}

void test_actions()
{
    const auto a = mask({1, 3, 7, 12, 15, 16, 17, 18});
    const auto rotate = a | mask({5, 6, 8, 9});
    const auto rotateLock = a | mask({5, 9, 10, 14});
    const auto tongue = a | mask({10, 11, 14});
    const auto tongueLock = a | mask({10, 14});
    const auto lift = a | mask({2, 4});
    const std::uint32_t unfold[] = {rotate, rotateLock, tongue, tongueLock, a, lift};
    const std::uint32_t fold[] = {lift, a, tongue, tongueLock, rotate, rotateLock};

    CHECK(ESP_OK == fold_sequence_init());
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());
    CHECK(ESP_OK != press(ui::ActionGroup::Unfold, 1));
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));

    for (auto group : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
    {
        const auto *expected = group == ui::ActionGroup::Unfold ? unfold : fold;
        for (unsigned index = 1; index <= ui::ACTION_COUNT; ++index)
        {
            for (unsigned other = index + 1; other <= ui::ACTION_COUNT; ++other)
                CHECK(expected[index - 1] != expected[other - 1]);
            CHECK((expected[index - 1] & mask({13})) == 0);
            CHECK((expected[index - 1] >> 18) == 0);
            CHECK(__builtin_popcount(expected[index - 1]) <= 12);
            CHECK(ESP_OK == press(group, index));
            check_selection(group, index, expected[index - 1]);
            CHECK(ESP_OK == press(group, index));
            CHECK(0 == output_mask());
            CHECK(0 == fold_sequence_selection().active_index());
        }
    }

    for (auto firstGroup : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
    {
        for (unsigned first = 1; first <= ui::ACTION_COUNT; ++first)
        {
            for (auto secondGroup : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
            {
                const auto *expected = secondGroup == ui::ActionGroup::Unfold ? unfold : fold;
                for (unsigned second = 1; second <= ui::ACTION_COUNT; ++second)
                {
                    CHECK(ESP_OK == fold_sequence_safety_clear());
                    CHECK(ESP_OK == press(firstGroup, first));
                    const auto previous = output_mask();
                    outputHistory.clear();
                    CHECK(ESP_OK == press(secondGroup, second));
                    const auto next = output_mask();
                    for (auto intermediate : outputHistory)
                        CHECK((intermediate & ~previous) == 0 || (intermediate & ~next) == 0);
                    if (firstGroup == secondGroup && first == second)
                    {
                        CHECK(0 == output_mask());
                        CHECK(0 == fold_sequence_selection().active_index());
                    }
                    else
                    {
                        check_selection(secondGroup, second, expected[second - 1]);
                    }
                }
            }
        }
    }

    for (auto group : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
    {
        for (unsigned index = 1; index <= ui::ACTION_COUNT; ++index)
        {
            CHECK(ESP_OK == press(group, index));
            const auto before = output_mask();
            const bool latched = (group == ui::ActionGroup::Unfold && index == 6) ||
                                 (group == ui::ActionGroup::Fold && index == 1);
            for (int page = 0; page < 4; ++page)
            {
                CHECK(ESP_OK == fold_sequence_cancel());
                CHECK(output_mask() == (latched ? before : 0));
                CHECK(fold_sequence_selection().active_index() == (latched ? index : 0));
            }
            CHECK(ESP_OK == fold_sequence_safety_clear());
        }
    }

    CHECK(ESP_OK == press(ui::ActionGroup::Unfold, 6));
    outputHistory.clear();
    CHECK(ESP_OK == fold_sequence_apply_current_step());
    check_selection(ui::ActionGroup::Unfold, 6, lift);
    for (auto intermediate : outputHistory) CHECK(intermediate == lift);
    CHECK(ESP_OK == press(ui::ActionGroup::Fold, 1));
    check_selection(ui::ActionGroup::Fold, 1, lift);
    CHECK(!fold_sequence_selection().is_lit(ui::ActionGroup::Unfold, 6));
    CHECK(ESP_OK == press(ui::ActionGroup::Unfold, 1));
    check_selection(ui::ActionGroup::Unfold, 1, rotate);
    CHECK((output_mask() & mask({2, 4})) == 0);

    CHECK(hydraulic::PLANT_OUTPUTS[0] == lift);
    CHECK(hydraulic::PLANT_OUTPUTS[1] == lift);

    CHECK(ESP_OK == press(ui::ActionGroup::Unfold, 6));
    CHECK(ESP_OK == fold_sequence_set_vt_connected(false));
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());
    CHECK(ESP_OK != press(ui::ActionGroup::Unfold, 6));
    for (auto group : {ui::ActionGroup::Unfold, ui::ActionGroup::Fold})
        for (unsigned index = 1; index <= ui::ACTION_COUNT; ++index)
            CHECK(fold_sequence_selection().style(group, index) == ui::ButtonStyle::Inactive);
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());

    CHECK(ESP_OK == press(ui::ActionGroup::Unfold, 6));
    CHECK(ESP_OK == fold_sequence_init());
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());
    CHECK(ESP_OK != press(ui::ActionGroup::Unfold, 6));
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));

    CHECK(ESP_OK == press(ui::ActionGroup::Fold, 1));
    energizingWritesBeforeFailure = 1;
    CHECK(ESP_OK != press(ui::ActionGroup::Unfold, 1));
    CHECK(health.has_fault());
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());
    CHECK(ESP_OK != press(ui::ActionGroup::Fold, 1));
    CHECK(ESP_OK == fold_sequence_safety_clear());
    CHECK(0 == output_mask());
}

void test_fault_while_active()
{
    CHECK(ESP_OK == fold_sequence_init());
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));
    CHECK(ESP_OK == press(ui::ActionGroup::Fold, 1));
    CHECK(output_mask() != 0);
    health.record_write_failure();
    CHECK(ESP_OK == fold_sequence_cancel());
    CHECK(0 == output_mask());
    CHECK(0 == fold_sequence_selection().active_index());
    CHECK(ESP_OK != press(ui::ActionGroup::Unfold, 6));
}

void test_lift_cutoff()
{
    const auto groupA = mask({1, 3, 7, 12, 15, 16, 17, 18});
    const auto fullLift = groupA | mask({2, 4});

    CHECK(ESP_OK == fold_sequence_init());
    CHECK(ESP_OK == fold_sequence_set_vt_connected(true));
    CHECK(ESP_OK == fold_sequence_set_lift_cutoff(true));
    CHECK(ESP_OK == press(ui::ActionGroup::Unfold, 6));
    CHECK(output_mask() == groupA);

    outputHistory.clear();
    CHECK(ESP_OK == press(ui::ActionGroup::Fold, 1));
    CHECK(output_mask() == groupA);
    CHECK(fold_sequence_selection().is_lit(ui::ActionGroup::Fold, 1));
    for (const auto outputs : outputHistory)
    {
        CHECK((outputs & mask({2, 4})) == 0);
    }

    for (int page = 0; page < 4; ++page)
    {
        CHECK(ESP_OK == fold_sequence_cancel());
        CHECK(output_mask() == groupA);
        CHECK(fold_sequence_selection().is_lit(ui::ActionGroup::Fold, 1));
    }

    CHECK(ESP_OK == fold_sequence_set_lift_cutoff(false));
    CHECK(output_mask() == fullLift);
    CHECK(ESP_OK == fold_sequence_safety_clear());
    CHECK(0 == output_mask());
}
} // namespace

hardware::OutputBoardHealth &mcp23017_output_health() { return health; }
void mcp23017_output_init() {}
MCP23017OutputLock::MCP23017OutputLock() { locked = true; }
MCP23017OutputLock::~MCP23017OutputLock() {}
esp_err_t mcp23017_read_register(std::uint8_t, std::uint8_t, std::uint8_t *value)
{
    *value = 0;
    return ESP_OK;
}
esp_err_t mcp23017_write_register_locked(std::uint8_t address, std::uint8_t reg, std::uint8_t value)
{
    if (reg != 0x12 && reg != 0x13) return ESP_OK;
    const auto logical = hardware::relay_output_byte(value);
    if (logical && energizingWritesBeforeFailure >= 0)
    {
        if (energizingWritesBeforeFailure-- == 0)
        {
            health.record_write_failure();
            return ESP_FAIL;
        }
    }
    if (address == MCP23017_1_ADDR) ports[reg == 0x12 ? 0 : 1] = logical;
    else if (address == MCP23017_2_ADDR && reg == 0x12) ports[2] = logical;
    outputHistory.push_back(output_mask());
    return ESP_OK;
}

int main(int argc, char **argv)
{
    if (argc == 2 && std::string(argv[1]) == "--dump") dump();
    else if (argc == 2 && std::string(argv[1]) == "--fault") test_fault_while_active();
    else if (argc == 2 && std::string(argv[1]) == "--cutoff") test_lift_cutoff();
    else test_actions();
}
