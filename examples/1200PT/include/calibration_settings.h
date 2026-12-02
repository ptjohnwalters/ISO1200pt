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

static constexpr std::uint16_t ADC_MAX_COUNT = 4095;
static constexpr std::uint16_t MIN_DIRECTION_SPAN = 200;

struct Points
{
    std::uint16_t fullRaise = 0;
    std::uint16_t limitedRaise = 0;
    std::uint16_t startPlant = 0;
    std::uint16_t stopPlant = 0;
    bool fullRaiseSet = false;
    bool limitedRaiseSet = false;
    bool startPlantSet = false;
    bool stopPlantSet = false;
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
            return points.fullRaiseSet;
        case Point::LimitedRaise:
            return points.limitedRaiseSet;
        case Point::StartPlant:
            return points.startPlantSet;
        case Point::StopPlant:
            return points.stopPlantSet;
    }
    return points.fullRaiseSet;
}

template <typename Reader>
void load_point(Reader read, Point point, Points &points)
{
    std::uint16_t storedValue = 0;
    if (read(key(point), storedValue) && (storedValue <= ADC_MAX_COUNT))
    {
        value(points, point) = storedValue;
        is_set(points, point) = true;
    }
}

template <typename Reader>
Points load_points(Reader read)
{
    Points points;
    load_point(read, Point::FullRaise, points);
    load_point(read, Point::LimitedRaise, points);
    load_point(read, Point::StartPlant, points);
    load_point(read, Point::StopPlant, points);
    if (points.fullRaiseSet && points.startPlantSet && points.stopPlantSet)
    {
        const int span = static_cast<int>(points.fullRaise) - points.stopPlant;
        const bool directionKnown =
            (span >= MIN_DIRECTION_SPAN) || (span <= -MIN_DIRECTION_SPAN);
        const bool invalidOrder =
            (span >= MIN_DIRECTION_SPAN && points.stopPlant > points.startPlant) ||
            (span <= -MIN_DIRECTION_SPAN && points.stopPlant < points.startPlant);
        if (directionKnown && invalidOrder)
        {
            points.startPlant = 0;
            points.stopPlant = 0;
            points.startPlantSet = false;
            points.stopPlantSet = false;
        }
    }
    return points;
}

enum class Direction : std::int8_t
{
    Down = -1,
    Up = 1
};

inline bool determine_direction(const Points &points, Direction &direction)
{
    if (!points.fullRaiseSet || !points.stopPlantSet)
    {
        return false;
    }
    const int span = static_cast<int>(points.fullRaise) - points.stopPlant;
    if ((span < MIN_DIRECTION_SPAN) && (span > -MIN_DIRECTION_SPAN))
    {
        return false;
    }
    direction = (span > 0) ? Direction::Up : Direction::Down;
    return true;
}

enum class SaveResult
{
    Saved,
    InvalidValue,
    InvalidOrder,
    StorageFailure
};

inline bool plant_order_is_valid(const Points &points,
                                 std::uint16_t startPlant,
                                 std::uint16_t stopPlant)
{
    if (!points.fullRaiseSet)
    {
        return true;
    }
    const int span = static_cast<int>(points.fullRaise) - stopPlant;
    if (span >= MIN_DIRECTION_SPAN) return stopPlant <= startPlant;
    if (span <= -MIN_DIRECTION_SPAN) return stopPlant >= startPlant;
    return true;
}

template <typename Writer>
SaveResult save_point(Point point, std::uint32_t newValue, Points &points, Writer write)
{
    if (newValue > ADC_MAX_COUNT)
    {
        return SaveResult::InvalidValue;
    }

    const auto candidate = static_cast<std::uint16_t>(newValue);
    std::uint16_t fullRaise = points.fullRaise;
    std::uint16_t startPlant = points.startPlant;
    std::uint16_t stopPlant = points.stopPlant;
    bool fullRaiseSet = points.fullRaiseSet;
    bool startPlantSet = points.startPlantSet;
    bool stopPlantSet = points.stopPlantSet;
    if (Point::FullRaise == point)
    {
        fullRaise = candidate;
        fullRaiseSet = true;
    }
    if (Point::StartPlant == point) startPlant = candidate;
    if (Point::StopPlant == point) stopPlant = candidate;
    if (Point::StartPlant == point) startPlantSet = true;
    if (Point::StopPlant == point) stopPlantSet = true;
    const int span = static_cast<int>(fullRaise) - stopPlant;
    const bool invalidOrder =
        (span >= MIN_DIRECTION_SPAN && stopPlant > startPlant) ||
        (span <= -MIN_DIRECTION_SPAN && stopPlant < startPlant);
    if (fullRaiseSet && startPlantSet && stopPlantSet && invalidOrder)
    {
        return SaveResult::InvalidOrder;
    }

    if (!write(key(point), candidate))
    {
        return SaveResult::StorageFailure;
    }
    value(points, point) = candidate;
    is_set(points, point) = true;
    return SaveResult::Saved;
}

// ─── BULK FILL HEADLAND ──────────────────────────────────────────────────────
// This setting is stored and displayed only; it is not wired to any output.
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
