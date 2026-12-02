#include <gtest/gtest.h>

#include "frame_lift_control.h"

namespace
{
calibration::Points increasing_points()
{
    calibration::Points points;
    points.fullRaise = 3600;
    points.limitedRaise = 2600;
    points.stopPlant = 1000;
    points.startPlant = 1500;
    points.hasFullRaise = true;
    points.hasLimitedRaise = true;
    points.hasStopPlant = true;
    points.hasStartPlant = true;
    return points;
}

calibration::Points decreasing_points()
{
    calibration::Points points = increasing_points();
    points.fullRaise = 500;
    points.limitedRaise = 1800;
    points.stopPlant = 3200;
    points.startPlant = 2500;
    return points;
}

constexpr std::uint32_t LIFT_OUTPUTS =
    hydraulic::GROUP_A | hydraulic::solenoid(2) | hydraulic::solenoid(4);

TEST(FrameLiftControlTest, RisingCountAtLimitDropsOnlySolenoidsTwoAndFour)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = increasing_points();

    ASSERT_TRUE(controller.sample(2500, 20) == false);
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));
    EXPECT_EQ(LIFT_OUTPUTS, controller.outputs_for(LIFT_OUTPUTS));

    EXPECT_FALSE(controller.sample(2599, 40));
    EXPECT_EQ(LIFT_OUTPUTS, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_FALSE(controller.sample(2600, 60));
    EXPECT_TRUE(controller.status().cutoff);
    EXPECT_EQ(hydraulic::GROUP_A, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_EQ(hydraulic::GROUP_A & ~hydraulic::solenoid(2),
              controller.outputs_for(LIFT_OUTPUTS) & ~hydraulic::solenoid(4));
}

TEST(FrameLiftControlTest, HysteresisReenergizesAfterReturningFortyCounts)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = increasing_points();
    ASSERT_FALSE(controller.sample(2500, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));
    ASSERT_FALSE(controller.sample(2600, 40));
    ASSERT_TRUE(controller.status().cutoff);

    EXPECT_FALSE(controller.sample(2561, 60));
    EXPECT_TRUE(controller.status().cutoff);
    EXPECT_FALSE(controller.sample(2560, 80));
    EXPECT_FALSE(controller.status().cutoff);
    EXPECT_EQ(LIFT_OUTPUTS, controller.outputs_for(LIFT_OUTPUTS));
}

TEST(FrameLiftControlTest, PressingAboveLimitStartsCutOffUntilHysteresisReturns)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = increasing_points();
    ASSERT_FALSE(controller.sample(2700, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));

    EXPECT_TRUE(controller.status().cutoff);
    EXPECT_EQ(hydraulic::GROUP_A, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_FALSE(controller.sample(2560, 40));
    EXPECT_FALSE(controller.status().cutoff);
}

TEST(FrameLiftControlTest, DecreasingCountUsesOppositeDirectionAndHysteresis)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = decreasing_points();
    ASSERT_FALSE(controller.sample(2000, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));
    EXPECT_FALSE(controller.sample(1799, 40));
    EXPECT_TRUE(controller.status().cutoff);
    EXPECT_EQ(hydraulic::GROUP_A, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_FALSE(controller.sample(1839, 60));
    EXPECT_TRUE(controller.status().cutoff);
    EXPECT_FALSE(controller.sample(1840, 80));
    EXPECT_FALSE(controller.status().cutoff);
    EXPECT_EQ(LIFT_OUTPUTS, controller.outputs_for(LIFT_OUTPUTS));
}

TEST(FrameLiftControlTest, FullLiftUsesSavedFullRaiseCount)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = increasing_points();
    ASSERT_FALSE(controller.sample(3500, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Full, points, 20));
    EXPECT_FALSE(controller.sample(3599, 40));
    EXPECT_FALSE(controller.status().cutoff);
    EXPECT_FALSE(controller.sample(3600, 60));
    EXPECT_TRUE(controller.status().cutoff);
}

TEST(FrameLiftControlTest, RefusesToArmWhenFullRaiseIsMissing)
{
    frame_lift::Controller controller;
    controller.start(0);
    auto points = increasing_points();
    points.hasFullRaise = false;
    ASSERT_FALSE(controller.sample(2500, 20));

    EXPECT_EQ(frame_lift::ArmResult::CalibrationMissing,
              controller.arm(frame_lift::Mode::Limited, points, 20));
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
}

TEST(FrameLiftControlTest, RefusesToArmWhenStopPlantIsMissing)
{
    frame_lift::Controller controller;
    controller.start(0);
    auto points = increasing_points();
    points.hasStopPlant = false;
    ASSERT_FALSE(controller.sample(2500, 20));

    EXPECT_EQ(frame_lift::ArmResult::CalibrationMissing,
              controller.arm(frame_lift::Mode::Full, points, 20));
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
}

TEST(FrameLiftControlTest, RefusesToArmWhenDirectionMarksAreTooClose)
{
    frame_lift::Controller controller;
    controller.start(0);
    auto points = increasing_points();
    points.fullRaise = 1199;
    points.stopPlant = 1000;
    ASSERT_FALSE(controller.sample(1100, 20));

    EXPECT_EQ(frame_lift::ArmResult::InvalidCalibration,
              controller.arm(frame_lift::Mode::Full, points, 20));
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
}

void test_invalid_sensor_count_faults_and_needs_repress(std::uint16_t invalidCount)
{
    frame_lift::Controller controller;
    controller.start(0);
    auto points = increasing_points();
    ASSERT_FALSE(controller.sample(2500, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));
    ASSERT_FALSE(controller.sample(invalidCount, 40));
    EXPECT_TRUE(controller.sample(invalidCount, 240));

    EXPECT_TRUE(controller.status().faultLatched);
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
    EXPECT_EQ(0U, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_EQ(frame_lift::ArmResult::RecoveryPending,
              controller.arm(frame_lift::Mode::Limited, points, 240));

    ASSERT_FALSE(controller.sample(2500, 260));
    ASSERT_FALSE(controller.sample(2500, 1260));
    EXPECT_TRUE(controller.status().faultLatched);
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
    EXPECT_EQ(0U, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 1260));
    EXPECT_EQ(frame_lift::Mode::Limited, controller.status().mode);
}

TEST(FrameLiftControlTest, BelowMinimumValidCountFaultClearsAndNeedsRepress)
{
    test_invalid_sensor_count_faults_and_needs_repress(163);
}

TEST(FrameLiftControlTest, AboveMaximumValidCountFaultClearsAndNeedsRepress)
{
    test_invalid_sensor_count_faults_and_needs_repress(3932);
}

TEST(FrameLiftControlTest, StaleSampleFaultClearsAndNeedsRepress)
{
    frame_lift::Controller controller;
    controller.start(0);
    const auto points = increasing_points();
    ASSERT_FALSE(controller.sample(2500, 20));
    ASSERT_EQ(frame_lift::ArmResult::Armed,
              controller.arm(frame_lift::Mode::Limited, points, 20));

    EXPECT_FALSE(controller.check_stale(219));
    EXPECT_TRUE(controller.check_stale(220));
    EXPECT_TRUE(controller.status().faultLatched);
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
    EXPECT_EQ(0U, controller.outputs_for(LIFT_OUTPUTS));
    EXPECT_EQ(frame_lift::ArmResult::RecoveryPending,
              controller.arm(frame_lift::Mode::Limited, points, 220));
}

TEST(FrameLiftControlTest, FaultAcknowledgementNeedsValidRecoveryAndNeverRearms)
{
    frame_lift::Controller controller;
    controller.start(0);
    ASSERT_FALSE(controller.sample(2500, 20));
    ASSERT_FALSE(controller.sample(163, 40));
    ASSERT_TRUE(controller.sample(163, 240));
    ASSERT_TRUE(controller.status().faultLatched);
    EXPECT_FALSE(controller.acknowledge_fault());

    ASSERT_FALSE(controller.sample(2500, 260));
    ASSERT_FALSE(controller.sample(2500, 1260));
    EXPECT_TRUE(controller.status().faultLatched);
    EXPECT_TRUE(controller.acknowledge_fault());
    EXPECT_FALSE(controller.status().faultLatched);
    EXPECT_EQ(frame_lift::Mode::None, controller.status().mode);
    EXPECT_EQ(LIFT_OUTPUTS, controller.outputs_for(LIFT_OUTPUTS));
}

TEST(FrameLiftControlTest, InclusiveSensorValidityBoundsUseRawCounts)
{
    EXPECT_FALSE(frame_lift::Controller::raw_count_valid(163));
    EXPECT_TRUE(frame_lift::Controller::raw_count_valid(164));
    EXPECT_TRUE(frame_lift::Controller::raw_count_valid(3931));
    EXPECT_FALSE(frame_lift::Controller::raw_count_valid(3932));
}
} // namespace
