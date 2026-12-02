#pragma once

#include "calibration_settings.h"
#include "esp_err.h"
#include "frame_lift_control.h"

namespace frame_height_sensor
{
esp_err_t start();
frame_lift::Status status();
bool acknowledge_fault();
frame_lift::ArmResult arm(frame_lift::Mode mode, const calibration::Points &points);
void disarm();
void check_stale();
} // namespace frame_height_sensor
