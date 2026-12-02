#pragma once

#include "calibration_settings.h"

#include <atomic>
#include <cstdint>

namespace frame_sensor
{
static constexpr std::uint16_t ADC_FULL_SCALE = 4095;
static constexpr std::uint16_t INVALID_BELOW_COUNT = 164;
static constexpr std::uint16_t INVALID_ABOVE_COUNT = 3931;
static constexpr std::uint16_t LIFT_HYSTERESIS_COUNTS = 40;
static constexpr std::int64_t SAMPLE_STALE_US = 200000;
static constexpr std::int64_t FAULT_HOLD_US = 200000;
static constexpr std::int64_t RECOVERY_VALID_US = 1000000;

inline bool reading_is_valid(std::uint16_t count)
{
    return (count >= INVALID_BELOW_COUNT) && (count <= INVALID_ABOVE_COUNT);
}

class LiftCutoff
{
public:
    bool arm(calibration::Direction direction, std::uint16_t limit, std::uint16_t count)
    {
        if (limit > ADC_FULL_SCALE || !reading_is_valid(count))
        {
            disarm();
            return false;
        }
        active = true;
        liftDirection = direction;
        limitCount = limit;
        solenoidsEnabled = is_safe_side(count);
        return true;
    }

    bool update(std::uint16_t count)
    {
        if (!active || !reading_is_valid(count)) return false;

        const bool previous = solenoidsEnabled;
        if (solenoidsEnabled && !is_safe_side(count))
        {
            solenoidsEnabled = false;
        }
        else if (!solenoidsEnabled && is_past_hysteresis(count))
        {
            solenoidsEnabled = true;
        }
        return previous != solenoidsEnabled;
    }

    void disarm()
    {
        active = false;
        solenoidsEnabled = true;
    }

    bool is_armed() const { return active; }
    bool are_solenoids_enabled() const { return solenoidsEnabled; }

private:
    bool is_safe_side(std::uint16_t count) const
    {
        return (calibration::Direction::Up == liftDirection)
            ? count < limitCount
            : count > limitCount;
    }

    bool is_past_hysteresis(std::uint16_t count) const
    {
        return (calibration::Direction::Up == liftDirection)
            ? static_cast<std::uint32_t>(count) + LIFT_HYSTERESIS_COUNTS <= limitCount
            : static_cast<std::uint32_t>(count) >=
                  static_cast<std::uint32_t>(limitCount) + LIFT_HYSTERESIS_COUNTS;
    }

    calibration::Direction liftDirection = calibration::Direction::Up;
    std::uint16_t limitCount = 0;
    bool active = false;
    bool solenoidsEnabled = true;
};

class FaultMonitor
{
public:
    bool observe_sample(std::uint16_t count, std::int64_t nowUs, bool faultLatched)
    {
        start_if_needed(nowUs);
        if (!reading_is_valid(count))
        {
            if (invalidSinceUs == 0) invalidSinceUs = nowUs;
            validSinceUs = 0;
            recoveryReady = false;
            return !faultLatched && (nowUs - invalidSinceUs) >= FAULT_HOLD_US;
        }

        invalidSinceUs = 0;
        if (faultLatched)
        {
            if (validSinceUs == 0) validSinceUs = nowUs;
            recoveryReady = (nowUs - validSinceUs) >= RECOVERY_VALID_US;
        }
        else
        {
            validSinceUs = 0;
            recoveryReady = false;
        }
        return false;
    }

    bool observe_staleness(std::int64_t nowUs, std::int64_t lastSampleUs, bool faultLatched)
    {
        start_if_needed(nowUs);
        const std::int64_t referenceUs =
            (lastSampleUs > 0) ? lastSampleUs : startedAtUs;
        if ((nowUs - referenceUs) < SAMPLE_STALE_US)
        {
            return false;
        }
        validSinceUs = 0;
        recoveryReady = false;
        return !faultLatched;
    }

    void observe_sample_failure()
    {
        validSinceUs = 0;
        recoveryReady = false;
    }

    bool recovery_is_ready() const { return recoveryReady; }

private:
    void start_if_needed(std::int64_t nowUs)
    {
        if (startedAtUs == 0) startedAtUs = nowUs;
    }

    std::int64_t startedAtUs = 0;
    std::int64_t invalidSinceUs = 0;
    std::int64_t validSinceUs = 0;
    bool recoveryReady = false;
};

class FaultLockout
{
public:
    void latch()
    {
        recoveryReady.store(false);
        faultLatched.store(true);
    }

    void set_recovery_ready(bool ready)
    {
        recoveryReady.store(ready);
    }

    bool is_latched() const { return faultLatched.load(); }
    bool is_recovery_ready() const { return recoveryReady.load(); }

    bool operator_press(bool sampleIsFreshAndValid)
    {
        if (!sampleIsFreshAndValid || !recoveryReady.load()) return false;
        bool expected = true;
        if (!faultLatched.compare_exchange_strong(expected, false)) return false;
        recoveryReady.store(false);
        return true;
    }

private:
    std::atomic<bool> faultLatched{false};
    std::atomic<bool> recoveryReady{false};
};
} // namespace frame_sensor
