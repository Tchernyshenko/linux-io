// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file iio_adc_driver.hpp
 * @brief Чтение каналов напряжения IIO через sysfs (SARADC RK3568).
 */

#pragma once

#include "iio_adc/iio_adc_result.hpp"
#include "linux_io/unique_fd.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace linux_io::iio_adc {

/**
 * @brief Каталог устройства IIO.
 */
struct IioAdcConfig {
    std::string device_path{"/sys/bus/iio/devices/iio:device0"}; ///< Каталог sysfs или `/dev/iio:deviceN`. Узел `/dev`
                                                                 ///< open() переводит в `/sys/bus/iio/devices/`.
};

/**
 * @brief Один SARADC: имя, масштаб и сырые каналы in_voltageN_raw.
 */
class IioAdcDriver final {
public:
    static constexpr std::uint32_t kMaxChannels = 8; ///< Столько дескрипторов каналов держит драйвер.

    /** @brief Запоминает путь. Файлы открывает open(). */
    explicit IioAdcDriver(IioAdcConfig config = {});

    ~IioAdcDriver();

    IioAdcDriver(const IioAdcDriver&) = delete;
    IioAdcDriver& operator=(const IioAdcDriver&) = delete;
    IioAdcDriver(IioAdcDriver&&) = delete;
    IioAdcDriver& operator=(IioAdcDriver&&) = delete;

    /**
     * @brief Читает name и in_voltage_scale. Повторный вызов на уже открытом устройстве ничего не перечитывает.
     *
     * Неудача не меняет ни путь, ни имя, ни масштаб: состояние публикуется только при успехе.
     * Файл масштаба читается с точкой как десятичным разделителем независимо от глобальной локали.
     */
    [[nodiscard]] IioAdcResult open();

    /** @brief Закрывает каналы и забывает путь и имя. Последний масштаб не сбрасывает. */
    void close();

    /** @brief true после успешного open(), пока не звали close(). */
    [[nodiscard]] bool isOpen() const noexcept;

    /**
     * @brief Сырой код канала в @p out_raw. Канал должен быть меньше kMaxChannels.
     *
     * До успеха @p out_raw не меняется. Сигнал (EINTR) замер не прерывает.
     * Текст замера: целое 0..65535 и только пробельный хвост.
     */
    [[nodiscard]] IioAdcResult readRaw(std::uint32_t channel, std::uint16_t& out_raw);

    /**
     * @brief Напряжение канала в вольтах: сырой код, умноженный на scale().
     *
     * До успеха @p out_volts не меняется.
     */
    [[nodiscard]] IioAdcResult readVolts(std::uint32_t channel, double& out_volts);

    /** @brief Атрибут sysfs `name`, например "saradc". Пусто, пока устройство не открыто. */
    [[nodiscard]] std::string name() const;

    /** @brief Каталог sysfs после open(). Пусто, пока устройство не открыто. */
    [[nodiscard]] std::string sysfsPath() const;

    /**
     * @brief Вольт на одну единицу сырого кода.
     *
     * До open() это умолчание 1.8/1023. После — масштаб из файла, уже переведённый в В/LSB.
     */
    [[nodiscard]] double scale() const noexcept;

    /**
     * @brief Переводит масштаб Rockchip в вольты на LSB.
     *
     * По ABI IIO in_voltage_scale задан в мВ/LSB (SARADC RK3568: ~1.76), а драйвер хранит В/LSB (~0.00176).
     * Эвристика: значение от 0.1 и выше считается мВ/LSB и делится на 1000, меньшее — уже В/LSB.
     * Ноль и отрицательное число заменяются умолчанием 1.8/1023.
     */
    [[nodiscard]] static double normalizeScaleToVoltsPerLsb(double scale) noexcept;

private:
    [[nodiscard]] static std::string resolveSysfsPath(std::string_view device_path);
    [[nodiscard]] bool ensureChannelFd(std::uint32_t channel);
    /** @brief Замер без замка. Вызывать под m_mutex. */
    [[nodiscard]] IioAdcResult readRawLocked(std::uint32_t channel, std::uint16_t& out_raw);
    void closeChannelFds();

    IioAdcConfig m_config;
    std::string m_sysfs_path;
    std::string m_name;
    double m_scale{1.8 / 1023.0}; ///< В/LSB. До успешного open() — умолчание.
    bool m_open{false};
    std::array<UniqueFd, kMaxChannels> m_channel_fds{};
    mutable std::mutex m_mutex; ///< open, close и чтение канала.
};

} // namespace linux_io::iio_adc
