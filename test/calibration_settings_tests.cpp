#include <gtest/gtest.h>

#include "calibration_settings.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace calibration;
using Values = std::map<std::string, std::uint16_t>;

Points load(const Values &stored, std::vector<std::string> *requested = nullptr)
{
    return load_points([&stored, requested](const char *name, std::uint16_t &value) {
        if (requested != nullptr) requested->emplace_back(name);
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });
}

TEST(CalibrationSettingsTest, MissingValuesStartBlank)
{
    const Points points = load({});

    EXPECT_FALSE(points.hasFullRaise);
    EXPECT_FALSE(points.hasLimitedRaise);
    EXPECT_FALSE(points.hasStartPlant);
    EXPECT_FALSE(points.hasStopPlant);
}

TEST(CalibrationSettingsTest, OutOfRangeCountsStartBlankIndependently)
{
    const Values stored = {
        {"full_raise_cnt", 4096},
        {"limited_cnt", 70},
        {"start_plant_cnt", 20},
        {"stop_plant_cnt", 65535},
    };
    const Points points = load(stored);

    EXPECT_FALSE(points.hasFullRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_EQ(70, points.limitedRaise);
    EXPECT_TRUE(points.hasStartPlant);
    EXPECT_EQ(20, points.startPlant);
    EXPECT_FALSE(points.hasStopPlant);
}

TEST(CalibrationSettingsTest, RawCountEndpointsAreValidAndNextCountIsRejected)
{
    Points points;
    std::vector<std::string> writes;
    const auto writer = [&writes](const char *name, std::uint16_t) {
        writes.emplace_back(name);
        return true;
    };

    EXPECT_EQ(SaveResult::Saved, save_point(Point::FullRaise, 0, points, writer));
    EXPECT_EQ(SaveResult::Saved, save_point(Point::LimitedRaise, 4095, points, writer));
    EXPECT_EQ(SaveResult::InvalidValue, save_point(Point::StartPlant, 4096, points, writer));
    EXPECT_EQ((std::vector<std::string>{"full_raise_cnt", "limited_cnt"}), writes);
    EXPECT_EQ(0, points.fullRaise);
    EXPECT_TRUE(points.hasFullRaise);
    EXPECT_EQ(4095, points.limitedRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_FALSE(points.hasStartPlant);
}

TEST(CalibrationSettingsTest, InvalidStoredPlantOrderAffectsOnlyPlantPair)
{
    const Values stored = {
        {"full_raise_cnt", 4000},
        {"limited_cnt", 3500},
        {"start_plant_cnt", 1000},
        {"stop_plant_cnt", 2000},
    };
    const Points points = load(stored);

    EXPECT_TRUE(points.hasFullRaise);
    EXPECT_EQ(4000, points.fullRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_EQ(3500, points.limitedRaise);
    EXPECT_FALSE(points.hasStartPlant);
    EXPECT_FALSE(points.hasStopPlant);
}

TEST(CalibrationSettingsTest, InvalidDecreasingDirectionStoredPlantOrderAffectsOnlyPlantPair)
{
    const Points points = load({
        {"full_raise_cnt", 500},
        {"limited_cnt", 800},
        {"start_plant_cnt", 3000},
        {"stop_plant_cnt", 2000},
    });

    EXPECT_TRUE(points.hasFullRaise);
    EXPECT_EQ(500, points.fullRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_EQ(800, points.limitedRaise);
    EXPECT_FALSE(points.hasStartPlant);
    EXPECT_FALSE(points.hasStopPlant);
}

TEST(CalibrationSettingsTest, InvalidStoredPlantOrderUsesPotDirection)
{
    const Points increasingCounts = load({
        {"full_raise_cnt", 4000},
        {"limited_cnt", 3500},
        {"start_plant_cnt", 2000},
        {"stop_plant_cnt", 1000},
    });
    const Points decreasingCounts = load({
        {"full_raise_cnt", 500},
        {"limited_cnt", 800},
        {"start_plant_cnt", 2000},
        {"stop_plant_cnt", 3000},
    });

    EXPECT_TRUE(increasingCounts.hasStartPlant);
    EXPECT_TRUE(increasingCounts.hasStopPlant);
    EXPECT_TRUE(decreasingCounts.hasStartPlant);
    EXPECT_TRUE(decreasingCounts.hasStopPlant);
}

TEST(CalibrationSettingsTest, LegacyKeysAreIgnoredAndNewKeysLoadIndependently)
{
    const Values stored = {
        {"transport", 91},
        {"plant", 12},
        {"full_raise", 88},
        {"limited_raise", 66},
        {"start_plant", 32},
        {"stop_plant", 10},
        {"full_raise_cnt", 4088},
        {"limited_cnt", 3666},
        {"start_plant_cnt", 3232},
        {"stop_plant_cnt", 1010},
    };
    std::vector<std::string> requested;
    const Points points = load(stored, &requested);

    EXPECT_TRUE(points.hasFullRaise);
    EXPECT_EQ(4088, points.fullRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_EQ(3666, points.limitedRaise);
    EXPECT_TRUE(points.hasStartPlant);
    EXPECT_EQ(3232, points.startPlant);
    EXPECT_TRUE(points.hasStopPlant);
    EXPECT_EQ(1010, points.stopPlant);
    EXPECT_EQ((std::vector<std::string>{
                  "full_raise_cnt", "limited_cnt", "start_plant_cnt", "stop_plant_cnt"}),
              requested);
}

TEST(CalibrationSettingsTest, LegacyPercentageAndDistanceValuesLoadBlank)
{
    const Values stored = {
        {"full_raise", 95},
        {"limited_raise", 75},
        {"start_plant", 15},
        {"stop_plant", 0},
    };
    std::vector<std::string> requested;
    const Points points = load(stored, &requested);

    EXPECT_FALSE(points.hasFullRaise);
    EXPECT_FALSE(points.hasLimitedRaise);
    EXPECT_FALSE(points.hasStartPlant);
    EXPECT_FALSE(points.hasStopPlant);
    EXPECT_EQ((std::vector<std::string>{
                  "full_raise_cnt", "limited_cnt", "start_plant_cnt", "stop_plant_cnt"}),
              requested);
}

TEST(CalibrationSettingsTest, NewStorageKeysFitNvsKeyLimit)
{
    EXPECT_LE(std::string("full_raise_cnt").size(), 15U);
    EXPECT_LE(std::string("limited_cnt").size(), 15U);
    EXPECT_LE(std::string("start_plant_cnt").size(), 15U);
    EXPECT_LE(std::string("stop_plant_cnt").size(), 15U);
}

TEST(CalibrationSettingsTest, SavingInvalidStartPlantDoesNotWriteOrChangeAnyPoint)
{
    Points points;
    points.fullRaise = 4000;
    points.limitedRaise = 3500;
    points.startPlant = 2000;
    points.stopPlant = 1000;
    points.hasFullRaise = points.hasLimitedRaise = points.hasStartPlant = points.hasStopPlant = true;
    const Points original = points;
    int writes = 0;

    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StartPlant, 999, points,
        [&writes](const char *, std::uint16_t) { ++writes; return true; }));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(original.fullRaise, points.fullRaise);
    EXPECT_EQ(original.limitedRaise, points.limitedRaise);
    EXPECT_EQ(original.startPlant, points.startPlant);
    EXPECT_EQ(original.stopPlant, points.stopPlant);
    EXPECT_EQ(original.hasFullRaise, points.hasFullRaise);
    EXPECT_EQ(original.hasLimitedRaise, points.hasLimitedRaise);
    EXPECT_EQ(original.hasStartPlant, points.hasStartPlant);
    EXPECT_EQ(original.hasStopPlant, points.hasStopPlant);
}

TEST(CalibrationSettingsTest, SavingInvalidStartPlantDoesNotWriteOrChangeAnyPointForDecreasingCounts)
{
    Points points;
    points.fullRaise = 500;
    points.limitedRaise = 800;
    points.startPlant = 2000;
    points.stopPlant = 3000;
    points.hasFullRaise = points.hasLimitedRaise = points.hasStartPlant = points.hasStopPlant = true;
    const Points original = points;
    int writes = 0;

    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StartPlant, 3001, points,
        [&writes](const char *, std::uint16_t) { ++writes; return true; }));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(original.fullRaise, points.fullRaise);
    EXPECT_EQ(original.limitedRaise, points.limitedRaise);
    EXPECT_EQ(original.startPlant, points.startPlant);
    EXPECT_EQ(original.stopPlant, points.stopPlant);
    EXPECT_EQ(original.hasFullRaise, points.hasFullRaise);
    EXPECT_EQ(original.hasLimitedRaise, points.hasLimitedRaise);
    EXPECT_EQ(original.hasStartPlant, points.hasStartPlant);
    EXPECT_EQ(original.hasStopPlant, points.hasStopPlant);
}

TEST(CalibrationSettingsTest, SavingInvalidStopPlantDoesNotWriteOrChangeAnyPoint)
{
    Points points;
    points.fullRaise = 500;
    points.limitedRaise = 800;
    points.startPlant = 2000;
    points.stopPlant = 3000;
    points.hasFullRaise = points.hasLimitedRaise = points.hasStartPlant = points.hasStopPlant = true;
    const Points original = points;
    int writes = 0;

    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StopPlant, 1999, points,
        [&writes](const char *, std::uint16_t) { ++writes; return true; }));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(original.fullRaise, points.fullRaise);
    EXPECT_EQ(original.limitedRaise, points.limitedRaise);
    EXPECT_EQ(original.startPlant, points.startPlant);
    EXPECT_EQ(original.stopPlant, points.stopPlant);
    EXPECT_EQ(original.hasFullRaise, points.hasFullRaise);
    EXPECT_EQ(original.hasLimitedRaise, points.hasLimitedRaise);
    EXPECT_EQ(original.hasStartPlant, points.hasStartPlant);
    EXPECT_EQ(original.hasStopPlant, points.hasStopPlant);
}

TEST(CalibrationSettingsTest, SavingInvalidStopPlantDoesNotWriteOrChangeAnyPointForIncreasingCounts)
{
    Points points;
    points.fullRaise = 4000;
    points.limitedRaise = 3500;
    points.startPlant = 2000;
    points.stopPlant = 1000;
    points.hasFullRaise = points.hasLimitedRaise = points.hasStartPlant = points.hasStopPlant = true;
    const Points original = points;
    int writes = 0;

    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StopPlant, 2001, points,
        [&writes](const char *, std::uint16_t) { ++writes; return true; }));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(original.fullRaise, points.fullRaise);
    EXPECT_EQ(original.limitedRaise, points.limitedRaise);
    EXPECT_EQ(original.startPlant, points.startPlant);
    EXPECT_EQ(original.stopPlant, points.stopPlant);
    EXPECT_EQ(original.hasFullRaise, points.hasFullRaise);
    EXPECT_EQ(original.hasLimitedRaise, points.hasLimitedRaise);
    EXPECT_EQ(original.hasStartPlant, points.hasStartPlant);
    EXPECT_EQ(original.hasStopPlant, points.hasStopPlant);
}

TEST(CalibrationSettingsTest, SavingInvalidPlantOrderWorksForBothSensorDirections)
{
    Points increasingCounts;
    increasingCounts.fullRaise = 4000;
    increasingCounts.stopPlant = 1000;
    increasingCounts.startPlant = 2000;
    increasingCounts.hasFullRaise = increasingCounts.hasStopPlant = increasingCounts.hasStartPlant = true;
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StartPlant, 999, increasingCounts,
        [](const char *, std::uint16_t) { return true; }));

    Points decreasingCounts;
    decreasingCounts.fullRaise = 500;
    decreasingCounts.stopPlant = 3000;
    decreasingCounts.startPlant = 2000;
    decreasingCounts.hasFullRaise = decreasingCounts.hasStopPlant = decreasingCounts.hasStartPlant = true;
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(
        Point::StartPlant, 3001, decreasingCounts,
        [](const char *, std::uint16_t) { return true; }));
}

TEST(CalibrationSettingsTest, MissingDirectionMarksDoNotBlockCalibrationSaves)
{
    Points points;
    EXPECT_EQ(SaveResult::Saved, save_point(
        Point::StopPlant, 3000, points,
        [](const char *, std::uint16_t) { return true; }));
    EXPECT_EQ(SaveResult::Saved, save_point(
        Point::StartPlant, 2000, points,
        [](const char *, std::uint16_t) { return true; }));
    EXPECT_TRUE(points.hasStopPlant);
    EXPECT_TRUE(points.hasStartPlant);
    EXPECT_FALSE(points.hasFullRaise);
}

TEST(CalibrationSettingsTest, StorageFailureDoesNotChangeSavedValue)
{
    Points points;
    points.fullRaise = 3500;
    points.hasFullRaise = true;
    const SaveResult result = save_point(
        Point::FullRaise,
        3800,
        points,
        [](const char *, std::uint16_t) { return false; }
    );

    EXPECT_EQ(SaveResult::StorageFailure, result);
    EXPECT_EQ(3500, points.fullRaise);
    EXPECT_TRUE(points.hasFullRaise);
}

TEST(CalibrationSettingsTest, SuccessfulSaveWritesOnlySelectedPoint)
{
    Points points;
    points.fullRaise = 3900;
    points.limitedRaise = 3500;
    points.startPlant = 2000;
    points.stopPlant = 1000;
    points.hasFullRaise = points.hasLimitedRaise = points.hasStartPlant = points.hasStopPlant = true;
    std::vector<std::pair<std::string, std::uint16_t>> writes;
    const SaveResult result = save_point(
        Point::LimitedRaise,
        3600,
        points,
        [&writes](const char *name, std::uint16_t value) {
            writes.emplace_back(name, value);
            return true;
        }
    );

    EXPECT_EQ(SaveResult::Saved, result);
    EXPECT_EQ((std::vector<std::pair<std::string, std::uint16_t>>{{"limited_cnt", 3600}}), writes);
    EXPECT_EQ(3900, points.fullRaise);
    EXPECT_EQ(3600, points.limitedRaise);
    EXPECT_EQ(2000, points.startPlant);
    EXPECT_EQ(1000, points.stopPlant);
    EXPECT_TRUE(points.hasFullRaise);
    EXPECT_TRUE(points.hasLimitedRaise);
    EXPECT_TRUE(points.hasStartPlant);
    EXPECT_TRUE(points.hasStopPlant);
}
} // namespace
