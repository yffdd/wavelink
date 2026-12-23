#pragma once

namespace SerialBaudRates {

struct Preset {
    int rate;
    int savedId;
};

// The main window stores these IDs independently of the display order.
constexpr Preset Presets[] = {
    {9600, 0}, {19200, 1}, {38400, 2}, {57600, 3}, {115200, 4},
    {230400, 230400}, {460800, 5}, {921600, 6}, {1000000, 7}, {2000000, 8}
};
constexpr int Maximum = 10000000;

} // namespace SerialBaudRates
