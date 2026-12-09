// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file iio_adc_driver.cpp
 * @brief Каталог sysfs IIO, масштаб В/LSB и чтение in_voltageN_raw.
 */

#include "iio_adc/iio_adc_driver.hpp"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <locale>
#include <string>
#include <unistd.h>
#include <utility>

namespace linux_io::iio_adc {

namespace {

/**
 * @brief С этого значения масштаб считается мВ/LSB, а не В/LSB.
 *
 * Для 10- и 12-битного SARADC столько вольт на единицу дали бы сотни вольт на полном коде.
 */
constexpr double kMillivoltScaleFrom = 0.1;

} // namespace

IioAdcDriver::IioAdcDriver(IioAdcConfig config) : m_config(std::move(config)) {}

IioAdcDriver::~IioAdcDriver() {
    close();
}

double IioAdcDriver::normalizeScaleToVoltsPerLsb(double scale) noexcept {
    if (scale <= 0.0) {
        return 1.8 / 1023.0;
    }
    if (scale >= kMillivoltScaleFrom) {
        return scale / 1000.0;
    }
    return scale;
}

std::string IioAdcDriver::resolveSysfsPath(std::string_view device_path) {
    if (device_path.empty()) {
        return {};
    }
    const std::string path(device_path);
    if (path.rfind("/dev/iio:device", 0) == 0) {
        return std::string("/sys/bus/iio/devices/") + path.substr(std::string("/dev/").size());
    }
    return path;
}

IioAdcResult IioAdcDriver::open() {
    std::scoped_lock lock(m_mutex);
    if (m_open) {
        return IioAdcResult::kOk;
    }

    // Состояние собираем в локальных переменных и публикуем только при успехе:
    // неудачный open() не меняет путь, имя и масштаб.
    std::string sysfs_path = resolveSysfsPath(m_config.device_path);
    if (sysfs_path.empty()) {
        return IioAdcResult::kInvalidConfig;
    }

    std::ifstream name_file(sysfs_path + "/name");
    if (!name_file) {
        return IioAdcResult::kOpenFailed;
    }
    std::string name;
    std::getline(name_file, name);
    if (!name.empty() && name.back() == '\r') {
        name.pop_back(); // getline уже снял '\n'
    }

    double volts_per_lsb = normalizeScaleToVoltsPerLsb(0.0); // умолчание, если файла масштаба нет
    std::ifstream scale_file(sysfs_path + "/in_voltage_scale");
    scale_file.imbue(std::locale::classic()); // точка как десятичный разделитель при любой глобальной локали
    double scale = 0.0;
    if (scale_file >> scale && scale > 0.0) {
        volts_per_lsb = normalizeScaleToVoltsPerLsb(scale);
    }

    m_sysfs_path = std::move(sysfs_path);
    m_name = std::move(name);
    m_scale = volts_per_lsb;
    m_open = true;
    return IioAdcResult::kOk;
}

void IioAdcDriver::close() {
    std::scoped_lock lock(m_mutex);
    closeChannelFds();
    m_open = false;
    m_sysfs_path.clear();
    m_name.clear();
}

bool IioAdcDriver::isOpen() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_open;
}

bool IioAdcDriver::ensureChannelFd(std::uint32_t channel) {
    if (channel >= kMaxChannels) {
        return false;
    }
    if (m_channel_fds[channel].valid()) {
        return true;
    }
    const std::string path = m_sysfs_path + "/in_voltage" + std::to_string(channel) + "_raw";
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    m_channel_fds[channel].reset(fd);
    return true;
}

void IioAdcDriver::closeChannelFds() {
    for (auto& fd : m_channel_fds) {
        fd.reset();
    }
}

IioAdcResult IioAdcDriver::readRawLocked(std::uint32_t channel, std::uint16_t& out_raw) {
    if (!m_open) {
        return IioAdcResult::kNotOpen;
    }
    if (!ensureChannelFd(channel)) {
        return IioAdcResult::kReadFailed;
    }

    // pread с нулевым смещением заменяет lseek + read: один системный вызов на замер.
    char buf[32]{};
    ssize_t n = 0;
    do {
        n = ::pread(m_channel_fds[channel].get(), buf, sizeof(buf) - 1, 0);
    } while (n < 0 && errno == EINTR); // сигнал не повод закрывать канал
    if (n <= 0) {
        // Дескриптор мог устареть (устройство перепривязано): закрываем, следующий замер откроет канал заново.
        m_channel_fds[channel].reset();
        return IioAdcResult::kReadFailed;
    }
    buf[n] = '\0';
    char* end = nullptr;
    const long value = std::strtol(buf, &end, 10);
    if (end == buf || value < 0 || value > 65535) {
        return IioAdcResult::kReadFailed;
    }
    // После числа допускается только пробельный хвост ("123\n"); "12abc" — не замер.
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end)) != 0) {
        ++end;
    }
    if (*end != '\0') {
        return IioAdcResult::kReadFailed;
    }
    out_raw = static_cast<std::uint16_t>(value);
    return IioAdcResult::kOk;
}

IioAdcResult IioAdcDriver::readRaw(std::uint32_t channel, std::uint16_t& out_raw) {
    std::scoped_lock lock(m_mutex);
    return readRawLocked(channel, out_raw);
}

IioAdcResult IioAdcDriver::readVolts(std::uint32_t channel, double& out_volts) {
    // Замер и масштаб читаются под одним замком: open() может менять m_scale из другого потока.
    std::scoped_lock lock(m_mutex);
    std::uint16_t raw = 0;
    const IioAdcResult result = readRawLocked(channel, raw);
    if (result != IioAdcResult::kOk) {
        return result;
    }
    out_volts = static_cast<double>(raw) * m_scale;
    return IioAdcResult::kOk;
}

std::string IioAdcDriver::name() const {
    std::scoped_lock lock(m_mutex);
    return m_name;
}

std::string IioAdcDriver::sysfsPath() const {
    std::scoped_lock lock(m_mutex);
    return m_sysfs_path;
}

double IioAdcDriver::scale() const noexcept {
    std::scoped_lock lock(m_mutex);
    return m_scale;
}

} // namespace linux_io::iio_adc
