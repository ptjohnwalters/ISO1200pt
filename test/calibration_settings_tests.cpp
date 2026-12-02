#include <gtest/gtest.h>

#include "calibration_settings.h"

#include <map>
#include <string>
#include <vector>

namespace
{
using namespace calibration;
using Values = std::map<std::string, std::uint16_t>;

TEST(CalibrationSettingsTest, MissingValuesUseIndependentSafeDefaults)
{
    const Values stored = {{"full_raise", 95}, {"limited_raise", 75}};
    std::vector<std::string> requested;
    const Points points = load_points([&stored, &requested](const char *name, std::uint16_t &value) {
        requested.emplace_back(name);
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });

    EXPECT_FALSE(points.fullRaiseSet);
    EXPECT_FALSE(points.limitedRaiseSet);
    EXPECT_FALSE(points.startPlantSet);
    EXPECT_FALSE(points.stopPlantSet);
    EXPECT_EQ(0, points.fullRaise);
    EXPECT_EQ((std::vector<std::string>{
                  "full_raise_cnt", "limited_cnt", "start_plant_cnt", "stop_plant_cnt"}),
              requested);
}

TEST(CalibrationSettingsTest, OutOfRangeAndCorruptValuesUseSafeDefaults)
{
    const Values stored = {
        {"full_raise_cnt", 4096},
        {"limited_cnt", 3070},
        {"start_plant_cnt", 1800},
        {"stop_plant_cnt", 3500},
    };
    const Points points = load_points([&stored](const char *name, std::uint16_t &value) {
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });

    EXPECT_FALSE(points.fullRaiseSet);
    EXPECT_TRUE(points.limitedRaiseSet);
    EXPECT_EQ(3070, points.limitedRaise);
    EXPECT_TRUE(points.startPlantSet);
    EXPECT_TRUE(points.stopPlantSet);
}

TEST(CalibrationSettingsTest, InvalidStoredPlantOrderDefaultsOnlyPlantPair)
{
    Points points;
    const Values stored = {
        {"full_raise_cnt", 3000},
        {"limited_cnt", 2800},
        {"start_plant_cnt", 900},
        {"stop_plant_cnt", 1200},
    };
    points = load_points([&stored](const char *name, std::uint16_t &value) {
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });

    EXPECT_TRUE(points.fullRaiseSet);
    EXPECT_EQ(3000, points.fullRaise);
    EXPECT_TRUE(points.limitedRaiseSet);
    EXPECT_EQ(2800, points.limitedRaise);
    EXPECT_FALSE(points.startPlantSet);
    EXPECT_FALSE(points.stopPlantSet);
}

TEST(CalibrationSettingsTest, LegacyKeysAreIgnoredAndNewKeysLoadIndependently)
{
    const Values stored = {
        {"full_raise", 88},
        {"limited_raise", 66},
        {"start_plant", 32},
        {"stop_plant", 10},
        {"full_raise_cnt", 3200},
        {"limited_cnt", 2800},
        {"start_plant_cnt", 1400},
        {"stop_plant_cnt", 1000},
    };
    std::vector<std::string> requested;
    const Points points = load_points([&stored, &requested](const char *name, std::uint16_t &value) {
        requested.emplace_back(name);
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });

    EXPECT_EQ(3200, points.fullRaise);
    EXPECT_EQ(2800, points.limitedRaise);
    EXPECT_EQ(1400, points.startPlant);
    EXPECT_EQ(1000, points.stopPlant);
    EXPECT_EQ((std::vector<std::string>{
                  "full_raise_cnt", "limited_cnt", "start_plant_cnt", "stop_plant_cnt"}),
              requested);
}

TEST(CalibrationSettingsTest, InvalidStartOrStopDoesNotWriteOrChangeValues)
{
    Points points;
    points.fullRaise = 3000;
    points.fullRaiseSet = true;
    points.limitedRaise = 2800;
    points.limitedRaiseSet = true;
    points.startPlant = 2000;
    points.startPlantSet = true;
    points.stopPlant = 1000;
    points.stopPlantSet = true;
    int writes = 0;
    const auto writer = [&writes](const char *, std::uint16_t) {
        ++writes;
        return true;
    };

    EXPECT_EQ(SaveResult::InvalidOrder, save_point(Point::StartPlant, 900, points, writer));
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(Point::StopPlant, 2100, points, writer));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(3000, points.fullRaise);
    EXPECT_EQ(2800, points.limitedRaise);
    EXPECT_EQ(2000, points.startPlant);
    EXPECT_EQ(1000, points.stopPlant);
    EXPECT_TRUE(points.fullRaiseSet);
    EXPECT_TRUE(points.limitedRaiseSet);
    EXPECT_TRUE(points.startPlantSet);
    EXPECT_TRUE(points.stopPlantSet);

    points.fullRaise = 1000;
    points.startPlant = 2500;
    points.stopPlant = 3000;
    const Points beforeDownDirection = points;
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(Point::StartPlant, 3100, points, writer));
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(Point::StopPlant, 2400, points, writer));
    EXPECT_EQ(0, writes);
    EXPECT_EQ(beforeDownDirection.fullRaise, points.fullRaise);
    EXPECT_EQ(beforeDownDirection.limitedRaise, points.limitedRaise);
    EXPECT_EQ(beforeDownDirection.startPlant, points.startPlant);
    EXPECT_EQ(beforeDownDirection.stopPlant, points.stopPlant);
    EXPECT_EQ(beforeDownDirection.fullRaiseSet, points.fullRaiseSet);
    EXPECT_EQ(beforeDownDirection.limitedRaiseSet, points.limitedRaiseSet);
    EXPECT_EQ(beforeDownDirection.startPlantSet, points.startPlantSet);
    EXPECT_EQ(beforeDownDirection.stopPlantSet, points.stopPlantSet);

    Points partial;
    partial.fullRaise = 3000;
    partial.fullRaiseSet = true;
    partial.startPlant = 900;
    partial.startPlantSet = true;
    EXPECT_EQ(SaveResult::InvalidOrder, save_point(Point::StopPlant, 1200, partial, writer));
    EXPECT_EQ(0, writes);
    EXPECT_FALSE(partial.stopPlantSet);
    EXPECT_EQ(0, partial.stopPlant);
}

TEST(CalibrationSettingsTest, StorageFailureDoesNotChangeSavedValue)
{
    Points points;
    EXPECT_EQ(SaveResult::StorageFailure, save_point(
        Point::FullRaise, 3000, points, [](const char *, std::uint16_t) { return false; }));
    EXPECT_FALSE(points.fullRaiseSet);
    EXPECT_EQ(0, points.fullRaise);
}

TEST(CalibrationSettingsTest, SuccessfulSaveWritesOnlySelectedPoint)
{
    Points points;
    points.fullRaise = 3500;
    points.fullRaiseSet = true;
    points.startPlant = 1800;
    points.startPlantSet = true;
    points.stopPlant = 1000;
    points.stopPlantSet = true;
    std::string writtenKey;
    std::uint16_t writtenValue = 0;
    Values stored;
    int writes = 0;
    const SaveResult result = save_point(
        Point::LimitedRaise, 3200, points,
        [&writtenKey, &writtenValue, &writes, &stored](const char *name, std::uint16_t value) {
            writtenKey = name;
            writtenValue = value;
            stored[name] = value;
            ++writes;
            return true;
        });

    EXPECT_EQ(SaveResult::Saved, result);
    EXPECT_EQ(1, writes);
    EXPECT_EQ("limited_cnt", writtenKey);
    EXPECT_EQ(3200, writtenValue);
    EXPECT_EQ(3500, points.fullRaise);
    EXPECT_EQ(3200, points.limitedRaise);
    EXPECT_EQ(1800, points.startPlant);
    EXPECT_EQ(1000, points.stopPlant);
    const Points loaded = load_points([&stored](const char *name, std::uint16_t &value) {
        const auto found = stored.find(name);
        if (found == stored.end()) return false;
        value = found->second;
        return true;
    });
    EXPECT_TRUE(loaded.limitedRaiseSet);
    EXPECT_EQ(3200, loaded.limitedRaise);
}

TEST(CalibrationSettingsTest, CountRangeIsZeroThrough4095)
{
    Points points;
    EXPECT_EQ(SaveResult::Saved, save_point(
        Point::FullRaise, 0, points, [](const char *, std::uint16_t) { return true; }));
    EXPECT_EQ(SaveResult::Saved, save_point(
        Point::LimitedRaise, 4095, points, [](const char *, std::uint16_t) { return true; }));
    EXPECT_EQ(SaveResult::InvalidValue, save_point(
        Point::StartPlant, 4096, points, [](const char *, std::uint16_t) { return true; }));
    EXPECT_TRUE(points.fullRaiseSet);
    EXPECT_TRUE(points.limitedRaiseSet);
    EXPECT_FALSE(points.startPlantSet);
    EXPECT_EQ(0, points.fullRaise);
    EXPECT_EQ(4095, points.limitedRaise);
}

TEST(CalibrationSettingsTest, LiftArmingRequiresBothDirectionMarks)
{
    Points points;
    Direction direction = Direction::Up;
    EXPECT_FALSE(determine_direction(points, direction));
    points.fullRaiseSet = true;
    points.fullRaise = 3000;
    EXPECT_FALSE(determine_direction(points, direction));
    points.stopPlantSet = true;
    points.stopPlant = 1000;
    EXPECT_TRUE(determine_direction(points, direction));
    EXPECT_EQ(Direction::Up, direction);
    points.fullRaiseSet = false;
    EXPECT_FALSE(determine_direction(points, direction));
    points.fullRaiseSet = true;
    points.fullRaise = 1199;
    EXPECT_FALSE(determine_direction(points, direction));
}

TEST(CalibrationSettingsTest, PlantOrderValidationFollowsSensorDirection)
{
    Points points;
    points.fullRaiseSet = true;
    points.startPlantSet = true;
    points.stopPlantSet = true;
    points.fullRaise = 3000;
    points.stopPlant = 1000;
    points.startPlant = 2000;
    EXPECT_TRUE(plant_order_is_valid(points, 2000, 1000));
    EXPECT_FALSE(plant_order_is_valid(points, 900, 1000));
    EXPECT_TRUE(plant_order_is_valid(points, 900, 2850));

    points.fullRaise = 1000;
    points.stopPlant = 3000;
    points.startPlant = 2500;
    EXPECT_TRUE(plant_order_is_valid(points, 2500, 3000));
    EXPECT_FALSE(plant_order_is_valid(points, 3100, 3000));
}
} // namespace
