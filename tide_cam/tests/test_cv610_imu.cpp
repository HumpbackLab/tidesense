// SPDX-License-Identifier: GPL-3.0-or-later
#include "../recording/cv610/live-imu.h"

#include <cassert>

int main()
{
    using tide_cam_cv610::TimedAxes;
    constexpr uint64_t t = (uint64_t{1} << 54) + 1;
    const TimedAxes before{t, {1, -2, 3}}, after{t + 100, {5, -6, -1}};
    const TimedAxes gyro{t + 25, {0.5, -0.25, 2}};
    auto sample = interpolate(gyro, before, after);
    assert(sample.stamp_ns == gyro.time_ns);
    assert(sample.gyro == gyro.axes);
    assert((sample.accel == std::array<double, 3>{2, -3, 2}));
    assert(interpolate(before, before, after).accel == before.axes);
    for (auto stamp : {t - 1, t + 100}) {
        try {
            interpolate(TimedAxes{stamp, {}}, before, after);
            assert(false);
        } catch (const std::invalid_argument &) {
        }
    }
}
