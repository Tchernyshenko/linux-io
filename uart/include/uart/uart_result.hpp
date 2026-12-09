// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file uart_result.hpp
 * @brief Коды результата открытия и обмена по UART.
 */

#pragma once

#include <string_view>

namespace linux_io::uart {

/**
 * @brief Результат open, send и receive.
 *
 * Исключений нет: вызывающий смотрит код и пишет toString() в журнал.
 * Текст кода английский и стабильный, его сверяют тесты.
 */
enum class UartResult {
    kOk = 0,        ///< Обмен прошёл.
    kInvalidConfig, ///< Пустой путь, чужая скорость, пустой буфер или отрицательный таймаут.
    kNotOpen,       ///< Порт не открыт.
    kTimeout, ///< Дедлайн вышел или read() вернул 0: вторая сторона закрыла порт.
    kOpenFailed,      ///< open() не открыл узел.
    kConfigureFailed, ///< tcgetattr или tcsetattr не приняли raw 8N1.
    kSendFailed,      ///< write() оборвался не по сигналу.
    kRecvFailed,      ///< poll() или read() с ошибкой, это не таймаут.
};

/**
 * @brief Текст кода для журнала.
 * @param result Код операции.
 * @return Вид на строковый литерал. Незнакомый код даёт "unknown uart result".
 */
[[nodiscard]] constexpr std::string_view toString(UartResult result) noexcept {
    switch (result) {
    case UartResult::kOk:
        return "ok";
    case UartResult::kInvalidConfig:
        return "invalid config";
    case UartResult::kNotOpen:
        return "not open";
    case UartResult::kTimeout:
        return "timeout";
    case UartResult::kOpenFailed:
        return "open failed";
    case UartResult::kConfigureFailed:
        return "configure failed";
    case UartResult::kSendFailed:
        return "send failed";
    case UartResult::kRecvFailed:
        return "recv failed";
    }
    return "unknown uart result";
}

} // namespace linux_io::uart
