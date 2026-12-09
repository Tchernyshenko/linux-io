// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file gpio_line.cpp
 * @brief Запрос linehandle v1 и логический уровень одной линии.
 */

#include "gpio/gpio_line.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/gpio.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

namespace linux_io::gpio {
namespace {

/** Записать логическое значение в уже открытую линию. */
bool setValue(int fd, bool value) noexcept {
    gpiohandle_data data{};
    data.values[0] = value ? 1 : 0;
    return ::ioctl(fd, GPIOHANDLE_SET_LINE_VALUES_IOCTL, &data) >= 0;
}

// Имена флагов ядра, чтобы запрос читался как направление линии, а не как маска ioctl.
constexpr unsigned kHandleFlagOutput = GPIOHANDLE_REQUEST_OUTPUT;
constexpr unsigned kHandleFlagInput = GPIOHANDLE_REQUEST_INPUT;
constexpr unsigned kHandleFlagActiveLow = GPIOHANDLE_REQUEST_ACTIVE_LOW;

} // namespace

GpioLine::~GpioLine() {
    close();
}

std::string GpioLine::chipPath(std::string_view chip) {
    if (chip.empty()) {
        return {};
    }
    if (chip.front() == '/') {
        return std::string(chip);
    }
    return std::string("/dev/") + std::string(chip);
}

GpioResult GpioLine::open(const GpioLineConfig& config) {
    std::scoped_lock lock(m_mutex);
    if (m_fd.valid()) {
        return GpioResult::kOk;
    }
    if (config.offset < 0) {
        return GpioResult::kInvalidConfig;
    }

    const std::string path = chipPath(config.chip);
    if (path.empty()) {
        return GpioResult::kInvalidConfig;
    }

    const int chip_fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (chip_fd < 0) {
        return GpioResult::kOpenFailed;
    }
    UniqueFd chip(chip_fd);

    gpiohandle_request req{};
    req.lineoffsets[0] = static_cast<__u32>(config.offset);
    req.lines = 1;
    if (config.direction == GpioDirection::kOutput) {
        req.flags = kHandleFlagOutput;
        req.default_values[0] = 0;
    } else {
        req.flags = kHandleFlagInput;
    }
    if (config.active_low) {
        req.flags |= kHandleFlagActiveLow;
    }
    std::strncpy(req.consumer_label, config.consumer.c_str(), sizeof(req.consumer_label) - 1);

    if (::ioctl(chip.get(), GPIO_GET_LINEHANDLE_IOCTL, &req) < 0) {
        if (errno == EBUSY) {
            return GpioResult::kBusy;
        }
        return GpioResult::kRequestFailed;
    }
    if (req.fd < 0) {
        return GpioResult::kRequestFailed;
    }

    m_fd.reset(req.fd);
    m_output = config.direction == GpioDirection::kOutput;
    return GpioResult::kOk;
}

void GpioLine::close() {
    std::scoped_lock lock(m_mutex);
    if (m_output && m_fd.valid()) {
        // Безопасность: после освобождения линии ядро не гарантирует уровень, поэтому гасим выход явно.
        // Ошибку записи игнорируем: дескриптор всё равно закрывается.
        (void)setValue(m_fd.get(), false);
    }
    m_fd.reset();
    m_output = false;
}

bool GpioLine::isOpen() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_fd.valid();
}

GpioResult GpioLine::write(bool value) {
    std::scoped_lock lock(m_mutex);
    if (!m_fd.valid()) {
        return GpioResult::kNotOpen;
    }
    return setValue(m_fd.get(), value) ? GpioResult::kOk : GpioResult::kIoFailed;
}

GpioResult GpioLine::read(bool& out_value) {
    std::scoped_lock lock(m_mutex);
    if (!m_fd.valid()) {
        return GpioResult::kNotOpen;
    }
    gpiohandle_data data{};
    if (::ioctl(m_fd.get(), GPIOHANDLE_GET_LINE_VALUES_IOCTL, &data) < 0) {
        return GpioResult::kIoFailed;
    }
    out_value = data.values[0] != 0;
    return GpioResult::kOk;
}

} // namespace linux_io::gpio
