// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file iio_adc_result.hpp
 * @brief Коды результата чтения АЦП через sysfs IIO.
 */

#pragma once

#include <string_view>

namespace linux_io::iio_adc {

/**
 * @brief Результат open и чтения канала.
 *
 * Исключений нет. Текст кода английский и стабильный, его сверяют тесты.
 */
enum class IioAdcResult {
    kOk = 0,        ///< Операция прошла.
    kInvalidConfig, ///< Пустой путь устройства.
    kNotOpen,       ///< open() ещё не прошёл.
    kOpenFailed,    ///< В каталоге sysfs нет файла name.
    kReadFailed, ///< Канал вне диапазона, файла нет или текст замера не разобрался.
};

/**
 * @brief Текст кода для журнала.
 * @param result Код операции.
 * @return Вид на строковый литерал. Незнакомый код даёт "unknown iio_adc result".
 */
[[nodiscard]] constexpr std::string_view toString(IioAdcResult result) noexcept {
    switch (result) {
    case IioAdcResult::kOk:
        return "ok";
    case IioAdcResult::kInvalidConfig:
        return "invalid config";
    case IioAdcResult::kNotOpen:
        return "not open";
    case IioAdcResult::kOpenFailed:
        return "open failed";
    case IioAdcResult::kReadFailed:
        return "read failed";
    }
    return "unknown iio_adc result";
}

} // namespace linux_io::iio_adc
