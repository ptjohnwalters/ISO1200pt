#pragma once

#include "esp_err.h"

using i2c_port_t = int;
constexpr i2c_port_t I2C_NUM_0 = 0;
constexpr int I2C_MODE_MASTER = 0;

struct i2c_config_t
{
    int mode;
    int sda_io_num;
    int scl_io_num;
    int sda_pullup_en;
    int scl_pullup_en;
    struct { int clk_speed; } master;
};

inline esp_err_t i2c_param_config(i2c_port_t, const i2c_config_t *) { return ESP_OK; }
inline esp_err_t i2c_driver_install(i2c_port_t, int, int, int, int) { return ESP_OK; }
