// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../include/tide_imu_sample.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <unistd.h>

namespace tide_cam_cv610 {

struct TimedAxes {
    uint64_t time_ns;
    std::array<double, 3> axes;
};

// Gyro is the time base. Subtract integer nanosecond stamps before
// converting intervals to double, including at long device uptimes.
inline ImuSample interpolate(const TimedAxes &gyro, const TimedAxes &before, const TimedAxes &after)
{
    if (gyro.time_ns < before.time_ns || gyro.time_ns >= after.time_ns)
        throw std::invalid_argument("Accelerometer readings must bracket the gyro timestamp");
    const double alpha = double(gyro.time_ns - before.time_ns) / (after.time_ns - before.time_ns);
    ImuSample sample{gyro.time_ns, gyro.axes, {}};
    for (size_t i = 0; i < sample.accel.size(); ++i)
        sample.accel[i] = before.axes[i] + alpha * (after.axes[i] - before.axes[i]);
    return sample;
}

class LiveImu {
    struct Stream {
        std::filesystem::path sysfs;
        std::deque<TimedAxes> samples;
        uint64_t first = 0, last = 0, count = 0, max_gap = 0, duplicates = 0;
        int fd = -1;
        double scale = 0;
        bool enabled = false;
        std::string original_clock;

        static std::string value(const std::filesystem::path &path)
        {
            std::string text;
            if (!(std::ifstream(path) >> text))
                throw std::runtime_error("Cannot read " + path.string());
            return text;
        }

        void setting(const std::string &name, const std::string &text)
        {
            std::ofstream out(sysfs / name);
            out << text << '\n' << std::flush;
            if (!out)
                throw std::runtime_error("Cannot write IIO setting " + (sysfs / name).string());
        }

        void open_device(const std::string &name, const std::string &channel)
        {
            for (const auto &device : std::filesystem::directory_iterator("/sys/bus/iio/devices")) {
                if (device.path().filename().string().rfind("iio:device", 0) == 0 &&
                    value(device.path() / "name") == name) {
                    if (!sysfs.empty())
                        throw std::runtime_error("Multiple IIO devices named " + name);
                    sysfs = device.path();
                }
            }
            if (sysfs.empty())
                throw std::runtime_error("Cannot locate IIO device " + name);
            auto node = std::filesystem::path("/dev") / sysfs.filename();
            fd = open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) || value(sysfs / "buffer/enable") != "0")
                throw std::runtime_error("Cannot reserve " + node.string());

            original_clock = value(sysfs / "current_timestamp_clock");
            setting("current_timestamp_clock", "monotonic");
            setting("sampling_frequency", "208");
            const std::array<std::string, 4> channels = {channel + "_x", channel + "_y", channel + "_z", "in_timestamp"};
            for (size_t index = 0; index < channels.size(); ++index) {
                auto scan = "scan_elements/" + channels[index];
                if (value(sysfs / (scan + "_index")) != std::to_string(index) ||
                    value(sysfs / (scan + "_type")) != (index == 3 ? "le:s64/64>>0" : "le:s16/16>>0"))
                    throw std::runtime_error("Unexpected IIO layout for " + channels[index]);
                setting(scan + "_en", "1");
            }
            scale = std::stod(value(sysfs / (channel + "_scale")));
            if (!std::isfinite(scale) || scale <= 0)
                throw std::runtime_error("Invalid IIO scale for " + name);
            setting("buffer/length", "512");
            setting("buffer/watermark", "1");
            setting("buffer/enable", "1");
            enabled = true;
        }

        ~Stream()
        {
            if (fd < 0)
                return;
            try {
                if (enabled)
                    setting("buffer/enable", "0");
                if (!original_clock.empty() && original_clock != "monotonic")
                    setting("current_timestamp_clock", original_clock);
            } catch (const std::exception &error) {
                std::cerr << error.what() << '\n';
            }
            close(fd);
        }

        void read_samples()
        {
            constexpr size_t stride = 16; // Three le:s16 axes, padding, then the aligned le:s64 timestamp.
            uint8_t scans[32 * stride];
            const ssize_t size = read(fd, scans, sizeof(scans));
            if (size < 0 && (errno == EINTR || errno == EAGAIN))
                return;
            if (size <= 0 || size % stride)
                throw std::runtime_error("Invalid IIO scan read from " + sysfs.string());
            for (ssize_t offset = 0; offset < size; offset += stride) {
                const auto *scan = scans + offset;
                TimedAxes sample{};
                for (int i = 7; i >= 0; --i)
                    sample.time_ns = (sample.time_ns << 8) | scan[8 + i];
                for (size_t axis = 0; axis < 3; ++axis) {
                    int16_t raw = uint16_t(scan[axis * 2]) | (uint16_t(scan[axis * 2 + 1]) << 8);
                    sample.axes[axis] = raw * scale;
                }
                if (!sample.time_ns || sample.time_ns < last)
                    throw std::runtime_error("Invalid IIO timestamp " + std::to_string(sample.time_ns) +
                                             " after " + std::to_string(last) + " from " + sysfs.string());
                // The tagged FIFO can repeat a timestamp when INT1 is switched to DRDY.
                if (sample.time_ns == last) {
                    ++duplicates;
                    continue;
                }
                if (last) {
                    const auto gap = sample.time_ns - last;
                    if (gap > 15000000)
                        throw std::runtime_error("IIO sample gap " + std::to_string(gap) + " ns from " + sysfs.string());
                    if (gap > max_gap)
                        max_gap = gap;
                } else {
                    first = sample.time_ns;
                }
                last = sample.time_ns;
                ++count;
                if (samples.size() == 512)
                    throw std::runtime_error("IIO synchronization queue overflow");
                samples.push_back(sample);
            }
        }

        double rate() const { return last > first ? (count - 1) * 1e9 / (last - first) : 0; }
    } gyro_, accel_;

public:
    LiveImu()
    {
        gyro_.open_device("lsm6dso_gyro", "in_anglvel");
        accel_.open_device("lsm6dso_accel", "in_accel");
    }
    LiveImu(const LiveImu &) = delete;
    LiveImu &operator=(const LiveImu &) = delete;

    template<class Receive>
    bool through(double target, Receive receive)
    {
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now() + std::chrono::milliseconds(500);
        while (last_fused_ <= target) {
            if (!gyro_.samples.empty() && !accel_.samples.empty()) {
                const auto &gyro = gyro_.samples.front();
                while (accel_.samples.size() >= 2 && accel_.samples[1].time_ns <= gyro.time_ns)
                    accel_.samples.pop_front();
                const auto &before = accel_.samples.front();
                if (gyro.time_ns < before.time_ns) {
                    gyro_.samples.pop_front();
                    continue;
                }
                if (accel_.samples.size() >= 2) {
                    const auto &after = accel_.samples[1];
                    const ImuSample sample = interpolate(gyro, before, after);
                    receive(sample);
                    last_fused_ = sample.stamp_ns * 1e-9;
                    if (first_fused_ < 0)
                        first_fused_ = last_fused_;
                    gyro_.samples.pop_front();
                    continue;
                }
            }

            const auto wait = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
            if (wait <= 0)
                throw std::runtime_error("IMU did not bracket the camera time within 500 ms");
            pollfd fds[] = {{gyro_.fd, POLLIN, 0}, {accel_.fd, POLLIN, 0}};
            const int ready = poll(fds, 2, wait);
            if (ready < 0 && errno == EINTR)
                continue;
            if (ready < 0 || ((fds[0].revents | fds[1].revents) & (POLLERR | POLLHUP | POLLNVAL)))
                throw std::runtime_error("IIO poll failed");
            if (fds[0].revents & POLLIN)
                gyro_.read_samples();
            if (fds[1].revents & POLLIN)
                accel_.read_samples();
        }
        return first_fused_ <= target;
    }

    void report() const
    {
        std::cout << " gyro_samples=" << gyro_.count << " accel_samples=" << accel_.count
                  << " gyro_hz=" << gyro_.rate() << " accel_hz=" << accel_.rate()
                  << " gyro_max_gap_ms=" << gyro_.max_gap * 1e-6 << " accel_max_gap_ms=" << accel_.max_gap * 1e-6
                  << " gyro_duplicates=" << gyro_.duplicates << " accel_duplicates=" << accel_.duplicates;
    }

private:
    double first_fused_ = -1, last_fused_ = -1;
};

}
