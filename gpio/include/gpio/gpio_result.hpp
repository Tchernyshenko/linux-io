// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file gpio_result.hpp
 * @brief Коды результата линии GPIO через символьное устройство.
 */

#pragma once

#include <string_view>

namespace linux_io::gpio {

/**
 * @brief Результат open, write и read.
 *
 * Исключений нет. Текст кода английский и стабильный, его сверяют тесты.
 */
enum class GpioResult {
    kOk = 0,        ///< Операция прошла.
    kInvalidConfig, ///< Пустой чип или отрицательное смещение линии.
    kNotOpen,       ///< Линия не открыта.
    kOpenFailed,    ///< open() не открыл gpiochip.
    kRequestFailed, ///< Ядро не выдало linehandle, и это не занятость.
    kBusy,          ///< Линию уже держит другой процесс (EBUSY).
    kIoFailed,      ///< ioctl чтения или записи значения не прошёл.
};

/**
 * @brief Текст кода для журнала.
 * @param result Код операции.
 * @return Вид на строковый литерал. Незнакомый код даёт "unknown gpio result".
 */
[[nodiscard]] constexpr std::string_view toString(GpioResult result) noexcept {
    switch (result) {
    case GpioResult::kOk:
        return "ok";
    case GpioResult::kInvalidConfig:
        return "invalid config";
    case GpioResult::kNotOpen:
        return "not open";
    case GpioResult::kOpenFailed:
        return "open failed";
    case GpioResult::kRequestFailed:
        return "request failed";
    case GpioResult::kBusy:
        return "busy";
    case GpioResult::kIoFailed:
        return "io failed";
    }
    return "unknown gpio result";
}

} // namespace linux_io::gpio
