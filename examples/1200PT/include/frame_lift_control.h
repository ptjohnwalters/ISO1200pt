#pragma once

#include "calibration_settings.h"
#include "hydraulic_valves.h"

#include <cstdint>

namespace frame_lift
{
static constexpr std::uint16_t ADC_FULL_SCALE = 4095;
static constexpr std::uint16_t MIN_VALID_COUNT = 164;
static constexpr std::uint16_t MAX_VALID_COUNT = 3931;
static constexpr std::uint16_t HYSTERESIS_COUNTS = 40;
static constexpr std::uint64_t SAMPLE_TIMEOUT_MS = 200;
static constexpr std::uint64_t INVALID_HOLD_MS = 200;
static constexpr std::uint64_t RECOVERY_VALID_MS = 1000;

enum class Mode : std::uint8_t
{
    None,
    Limited,
    Full
};

enum class ArmResult : std::uint8_t
{
    Armed,
    CalibrationMissing,
    InvalidCalibration,
    SensorUnavailable,
    FaultLocked,
    RecoveryPending
};

struct Status
{
    bool hasSample = false;
    bool sampleValid = false;
    std::uint16_t rawCount = 0;
    std::uint64_t sampleTimeMs = 0;
    bool faultLatched = false;
    bool recoveryReady = false;
    std::uint32_t faultGeneration = 0;
    Mode mode = Mode::None;
    bool cutoff = false;
};

class Controller
{
public:
    void start(std::uint64_t nowMs)
    {
        startTimeMs = nowMs;
    }

    static bool raw_count_valid(std::uint16_t rawCount)
    {
        return rawCount >= MIN_VALID_COUNT && rawCount <= MAX_VALID_COUNT;
    }

    void force_fault()
    {
        if (!state.faultLatched) latch_fault();
    }

    Status status() const
    {
        return state;
    }

    bool sample(std::uint16_t rawCount, std::uint64_t nowMs)
    {
        state.hasSample = true;
        state.rawCount = rawCount;
        state.sampleTimeMs = nowMs;
        state.sampleValid = raw_count_valid(rawCount);

        if (!state.sampleValid)
        {
            invalidSinceMs = invalidSinceMs == NO_TIME ? nowMs : invalidSinceMs;
            recoverySinceMs = NO_TIME;
            state.recoveryReady = false;
            if (!state.faultLatched && nowMs - invalidSinceMs >= INVALID_HOLD_MS)
            {
                latch_fault();
                return true;
            }
            return false;
        }

        invalidSinceMs = NO_TIME;
        if (state.faultLatched)
        {
            recoverySinceMs = recoverySinceMs == NO_TIME ? nowMs : recoverySinceMs;
            if (nowMs - recoverySinceMs >= RECOVERY_VALID_MS)
            {
                state.recoveryReady = true;
            }
            return false;
        }

        update_limit(rawCount);
        return false;
    }

    bool check_stale(std::uint64_t nowMs)
    {
        const std::uint64_t lastSampleMs = state.hasSample ? state.sampleTimeMs : startTimeMs;
        if (nowMs - lastSampleMs < SAMPLE_TIMEOUT_MS)
        {
            return false;
        }
        recoverySinceMs = NO_TIME;
        state.recoveryReady = false;
        if (state.faultLatched) return false;
        latch_fault();
        return true;
    }

    bool acknowledge_fault()
    {
        if (!state.faultLatched) return true;
        if (!state.recoveryReady) return false;
        state.faultLatched = false;
        state.recoveryReady = false;
        recoverySinceMs = NO_TIME;
        return true;
    }

    ArmResult arm(Mode mode, const calibration::Points &points, std::uint64_t nowMs)
    {
        check_stale(nowMs);
        if (!acknowledge_fault()) return ArmResult::RecoveryPending;

        state.mode = Mode::None;
        state.cutoff = false;
        if (!state.hasSample || nowMs - state.sampleTimeMs >= SAMPLE_TIMEOUT_MS ||
            !state.sampleValid)
        {
            return ArmResult::SensorUnavailable;
        }
        if (!points.hasFullRaise || !points.hasStopPlant)
        {
            return ArmResult::CalibrationMissing;
        }
        const std::uint16_t separation = points.fullRaise > points.stopPlant
            ? static_cast<std::uint16_t>(points.fullRaise - points.stopPlant)
            : static_cast<std::uint16_t>(points.stopPlant - points.fullRaise);
        if (separation < calibration::MIN_LIFT_MARK_SEPARATION)
        {
            return ArmResult::InvalidCalibration;
        }
        if (Mode::Limited == mode && !points.hasLimitedRaise)
        {
            return ArmResult::CalibrationMissing;
        }
        if (Mode::Limited == mode && points.limitedRaise > calibration::RAW_COUNT_MAX)
        {
            return ArmResult::InvalidCalibration;
        }
        if (Mode::None == mode)
        {
            return ArmResult::CalibrationMissing;
        }

        risingCounts = points.fullRaise > points.stopPlant;
        limitCount = Mode::Limited == mode ? points.limitedRaise : points.fullRaise;
        state.mode = mode;
        state.cutoff = reached_limit(state.rawCount);
        return ArmResult::Armed;
    }

    void disarm()
    {
        state.mode = Mode::None;
        state.cutoff = false;
    }

    std::uint32_t outputs_for(std::uint32_t requestedOutputs) const
    {
        if (state.faultLatched) return 0;
        if (state.cutoff && Mode::None != state.mode)
        {
            requestedOutputs &= ~(hydraulic::solenoid(2) | hydraulic::solenoid(4));
        }
        return requestedOutputs;
    }

private:
    static constexpr std::uint64_t NO_TIME = UINT64_MAX;

    bool reached_limit(std::uint16_t rawCount) const
    {
        return risingCounts ? rawCount >= limitCount : rawCount <= limitCount;
    }

    bool returned_past_limit(std::uint16_t rawCount) const
    {
        if (risingCounts)
        {
            return static_cast<std::int32_t>(rawCount) <=
                   static_cast<std::int32_t>(limitCount) - HYSTERESIS_COUNTS;
        }
        return static_cast<std::uint32_t>(rawCount) >=
               static_cast<std::uint32_t>(limitCount) + HYSTERESIS_COUNTS;
    }

    void update_limit(std::uint16_t rawCount)
    {
        if (Mode::None == state.mode) return;
        if (!state.cutoff && reached_limit(rawCount))
        {
            state.cutoff = true;
        }
        else if (state.cutoff && returned_past_limit(rawCount))
        {
            state.cutoff = false;
        }
    }

    void latch_fault()
    {
        state.faultLatched = true;
        state.recoveryReady = false;
        state.mode = Mode::None;
        state.cutoff = false;
        recoverySinceMs = NO_TIME;
        ++state.faultGeneration;
    }

    Status state;
    std::uint64_t startTimeMs = 0;
    std::uint64_t invalidSinceMs = NO_TIME;
    std::uint64_t recoverySinceMs = NO_TIME;
    std::uint16_t limitCount = 0;
    bool risingCounts = true;
};
} // namespace frame_lift
