#pragma once

#include <cstdint>

namespace calibration
{
enum class Point
{
    FullRaise,
    LimitedRaise,
    StartPlant,
    StopPlant
};

static constexpr std::uint16_t RAW_COUNT_MAX = 4095;
static constexpr std::uint16_t MIN_LIFT_MARK_SEPARATION = 200;

struct Points
{
    std::uint16_t fullRaise = 0;
    std::uint16_t limitedRaise = 0;
    std::uint16_t startPlant = 0;
    std::uint16_t stopPlant = 0;
    bool hasFullRaise = false;
    bool hasLimitedRaise = false;
    bool hasStartPlant = false;
    bool hasStopPlant = false;
};

inline const char *key(Point point)
{
    switch (point)
    {
        case Point::FullRaise:
            return "full_raise_cnt";
        case Point::LimitedRaise:
            return "limited_cnt";
        case Point::StartPlant:
            return "start_plant_cnt";
        case Point::StopPlant:
            return "stop_plant_cnt";
    }
    return "";
}

inline std::uint16_t &value(Points &points, Point point)
{
    switch (point)
    {
        case Point::FullRaise:
            return points.fullRaise;
        case Point::LimitedRaise:
            return points.limitedRaise;
        case Point::StartPlant:
            return points.startPlant;
        case Point::StopPlant:
            return points.stopPlant;
    }
    return points.fullRaise;
}

inline bool &is_set(Points &points, Point point)
{
    switch (point)
    {
        case Point::FullRaise:
            return points.hasFullRaise;
        case Point::LimitedRaise:
            return points.hasLimitedRaise;
        case Point::StartPlant:
            return points.hasStartPlant;
        case Point::StopPlant:
            return points.hasStopPlant;
    }
    return points.hasFullRaise;
}

inline bool plant_order_valid(std::uint16_t fullRaise,
                              std::uint16_t startPlant,
                              std::uint16_t stopPlant)
{
    if (fullRaise == stopPlant) return false;
    return fullRaise > stopPlant ? stopPlant <= startPlant
                                 : stopPlant >= startPlant;
}

template <typename Reader>
void load_value(Reader read, Point point, std::uint16_t &storedValue, bool &isSet)
{
    std::uint16_t candidate = 0;
    if (!read(key(point), candidate) || (candidate > RAW_COUNT_MAX))
    {
        storedValue = 0;
        isSet = false;
        return;
    }
    storedValue = candidate;
    isSet = true;
}

template <typename Reader>
Points load_points(Reader read)
{
    Points points;
    load_value(read, Point::FullRaise, points.fullRaise, points.hasFullRaise);
    load_value(read, Point::LimitedRaise, points.limitedRaise, points.hasLimitedRaise);
    load_value(read, Point::StartPlant, points.startPlant, points.hasStartPlant);
    load_value(read, Point::StopPlant, points.stopPlant, points.hasStopPlant);

    if (points.hasFullRaise && points.hasStartPlant && points.hasStopPlant &&
        !plant_order_valid(points.fullRaise, points.startPlant, points.stopPlant))
    {
        points.startPlant = 0;
        points.stopPlant = 0;
        points.hasStartPlant = false;
        points.hasStopPlant = false;
    }
    return points;
}

enum class SaveResult
{
    Saved,
    InvalidValue,
    InvalidOrder,
    StorageFailure
};

template <typename Writer>
SaveResult save_point(Point point, std::uint32_t newValue, Points &points, Writer write)
{
    if (newValue > RAW_COUNT_MAX)
    {
        return SaveResult::InvalidValue;
    }

    if (Point::StartPlant == point && points.hasFullRaise && points.hasStopPlant &&
        !plant_order_valid(points.fullRaise,
                           static_cast<std::uint16_t>(newValue),
                           points.stopPlant))
    {
        return SaveResult::InvalidOrder;
    }
    if (Point::StopPlant == point && points.hasFullRaise && points.hasStartPlant &&
        !plant_order_valid(points.fullRaise,
                           points.startPlant,
                           static_cast<std::uint16_t>(newValue)))
    {
        return SaveResult::InvalidOrder;
    }
    if (!write(key(point), static_cast<std::uint16_t>(newValue)))
    {
        return SaveResult::StorageFailure;
    }
    value(points, point) = static_cast<std::uint16_t>(newValue);
    is_set(points, point) = true;
    return SaveResult::Saved;
}

// Stored and displayed only; this setting is not wired to any output.
static constexpr bool BULK_FILL_HEADLAND_DEFAULT = false;

inline const char *bulk_fill_headland_key()
{
    return "bulk_headland";
}

template <typename Reader>
bool load_bulk_fill_headland(Reader read)
{
    std::uint8_t storedValue = 0;
    if (!read(bulk_fill_headland_key(), storedValue) || (storedValue > 1))
    {
        return BULK_FILL_HEADLAND_DEFAULT;
    }
    return 1 == storedValue;
}

template <typename Writer>
SaveResult save_bulk_fill_headland(bool enabled, bool &state, Writer write)
{
    if (!write(bulk_fill_headland_key(), static_cast<std::uint8_t>(enabled ? 1 : 0)))
    {
        return SaveResult::StorageFailure;
    }
    state = enabled;
    return SaveResult::Saved;
}
} // namespace calibration
