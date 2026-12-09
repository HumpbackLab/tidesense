#pragma once

#include <array>
#include <cstdint>

struct ImuSample {
    uint64_t stamp_ns;
    std::array<double, 3> gyro{}, accel{};
};
