#include <gtest/gtest.h>

#include "frame_height_sensor.h"

namespace
{
using frame_sensor::FaultMonitor;
using frame_sensor::LiftCutoff;
using calibration::Direction;

TEST(FrameHeightSensorTest, RisingCountCutsOnlyAtLimitAndRearmsAfterHysteresis)
{
    LiftCutoff cutoff;
    ASSERT_TRUE(cutoff.arm(Direction::Up, 2000, 1800));
    EXPECT_TRUE(cutoff.are_solenoids_enabled());
    EXPECT_FALSE(cutoff.update(1999));
    EXPECT_TRUE(cutoff.update(2000));
    EXPECT_FALSE(cutoff.are_solenoids_enabled());
    EXPECT_FALSE(cutoff.update(1970));
    EXPECT_TRUE(cutoff.update(1960));
    EXPECT_TRUE(cutoff.are_solenoids_enabled());
}

TEST(FrameHeightSensorTest, DownwardPotCutsAtLimitAndRearmsOnTheSafeSide)
{
    LiftCutoff cutoff;
    ASSERT_TRUE(cutoff.arm(Direction::Down, 2000, 2200));
    EXPECT_TRUE(cutoff.are_solenoids_enabled());
    EXPECT_TRUE(cutoff.update(2000));
    EXPECT_FALSE(cutoff.are_solenoids_enabled());
    EXPECT_FALSE(cutoff.update(2020));
    EXPECT_TRUE(cutoff.update(2040));
    EXPECT_TRUE(cutoff.are_solenoids_enabled());
}

TEST(FrameHeightSensorTest, LiftPressedPastLimitStartsWithSolenoidsTwoAndFourOff)
{
    LiftCutoff upward;
    ASSERT_TRUE(upward.arm(Direction::Up, 1800, 1900));
    EXPECT_FALSE(upward.are_solenoids_enabled());
    EXPECT_FALSE(upward.update(1839));
    EXPECT_TRUE(upward.update(1760));
    EXPECT_TRUE(upward.are_solenoids_enabled());

    LiftCutoff downward;
    ASSERT_TRUE(downward.arm(Direction::Down, 1800, 1700));
    EXPECT_FALSE(downward.are_solenoids_enabled());
    EXPECT_FALSE(downward.update(1839));
    EXPECT_TRUE(downward.update(1840));
    EXPECT_TRUE(downward.are_solenoids_enabled());
}

TEST(FrameHeightSensorTest, CountValidityUsesFourAndNinetySixPercentBoundaries)
{
    EXPECT_FALSE(frame_sensor::reading_is_valid(163));
    EXPECT_TRUE(frame_sensor::reading_is_valid(164));
    EXPECT_TRUE(frame_sensor::reading_is_valid(3931));
    EXPECT_FALSE(frame_sensor::reading_is_valid(3932));
}

TEST(FrameHeightSensorTest, LowAndHighFaultsRequireTwoHundredMilliseconds)
{
    for (const std::uint16_t invalid : {std::uint16_t{100}, std::uint16_t{4000}})
    {
        FaultMonitor monitor;
        EXPECT_FALSE(monitor.observe_sample(invalid, 1000000, false));
        EXPECT_FALSE(monitor.observe_sample(invalid, 1199999, false));
        EXPECT_TRUE(monitor.observe_sample(invalid, 1200000, false));
    }
}

TEST(FrameHeightSensorTest, StaleSampleFaultsAtTwoHundredMilliseconds)
{
    FaultMonitor monitor;
    EXPECT_FALSE(monitor.observe_sample(2000, 1000000, false));
    EXPECT_FALSE(monitor.observe_staleness(1199999, 1000000, false));
    EXPECT_TRUE(monitor.observe_staleness(1200000, 1000000, false));
}

TEST(FrameHeightSensorTest, RecoveryNeedsOneSecondOfValidSamples)
{
    FaultMonitor monitor;
    EXPECT_FALSE(monitor.observe_sample(2000, 1000000, true));
    EXPECT_FALSE(monitor.recovery_is_ready());
    EXPECT_FALSE(monitor.observe_sample(2000, 1999999, true));
    EXPECT_FALSE(monitor.recovery_is_ready());
    EXPECT_FALSE(monitor.observe_sample(2000, 2000000, true));
    EXPECT_TRUE(monitor.recovery_is_ready());
}

TEST(FrameHeightSensorTest, FaultLockoutNeedsValidRecoveryAndAnOperatorPress)
{
    frame_sensor::FaultLockout lockout;
    lockout.latch();
    EXPECT_TRUE(lockout.is_latched());
    EXPECT_FALSE(lockout.operator_press(true));
    lockout.set_recovery_ready(true);
    EXPECT_FALSE(lockout.operator_press(false));
    EXPECT_TRUE(lockout.is_latched());
    EXPECT_TRUE(lockout.operator_press(true));
    EXPECT_FALSE(lockout.is_latched());
    EXPECT_FALSE(lockout.is_recovery_ready());
}
} // namespace
