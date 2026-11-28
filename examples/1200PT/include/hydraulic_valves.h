#pragma once

#include <cstdint>

namespace hydraulic
{
enum class Function : std::uint8_t
{
    None,
    Rotate,
    RotateLock,
    Tongue,
    TongueLock,
    Inner,
    LimitedLift,
    FullLift
};

constexpr std::uint32_t solenoid(unsigned number)
{
    return std::uint32_t{1} << (number - 1);
}

constexpr std::uint32_t GROUP_A = solenoid(1) | solenoid(3) | solenoid(7) |
                                  solenoid(12) | solenoid(15) | solenoid(16) |
                                  solenoid(17) | solenoid(18);

struct ValveRow
{
    Function function;
    std::uint32_t outputs;
};

// Each function has exactly one output set, independent of oil direction.
constexpr ValveRow VALVE_TABLE[] = {
    { Function::None, 0 },
    { Function::Rotate, GROUP_A | solenoid(5) | solenoid(6) | solenoid(8) | solenoid(9) },
    { Function::RotateLock, GROUP_A | solenoid(5) | solenoid(9) | solenoid(10) | solenoid(14) },
    { Function::Tongue, GROUP_A | solenoid(10) | solenoid(11) | solenoid(14) },
    { Function::TongueLock, GROUP_A | solenoid(10) | solenoid(14) },
    { Function::Inner, GROUP_A },
    { Function::LimitedLift, GROUP_A | solenoid(2) | solenoid(4) },
    { Function::FullLift, GROUP_A | solenoid(2) | solenoid(4) }
};

inline std::uint32_t outputs_for(Function function)
{
    for (const auto &row : VALVE_TABLE)
    {
        if (row.function == function) return row.outputs;
    }
    return 0;
}

constexpr Function UNFOLD_FUNCTIONS[] = {
    Function::Rotate, Function::RotateLock, Function::Tongue,
    Function::TongueLock, Function::Inner, Function::LimitedLift
};
constexpr Function FOLD_FUNCTIONS[] = {
    Function::FullLift, Function::Inner, Function::Tongue,
    Function::TongueLock, Function::Rotate, Function::RotateLock
};

constexpr Function PLANT_TABLE[] = {
    Function::LimitedLift,
    Function::FullLift
};
} // namespace hydraulic
