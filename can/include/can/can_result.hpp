// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file can_result.hpp
 * @brief Коды результата открытия и обмена SocketCAN.
 */

#pragma once

#include <string_view>

namespace linux_io::can {

/**
 * @brief Результат connect, send и receive.
 *
 * Исключений нет. Текст кода английский и стабильный, его сверяют тесты.
 */
enum class CanResult {
    kOk = 0, ///< Обмен прошёл.
    kInvalidConfig, ///< Пустое или слишком длинное имя интерфейса, либо dlc больше 8.
    kNotOpen,    ///< Сокет не открыт или его сменили, пока receive() ждал в poll().
    kTimeout,    ///< Дедлайн вышел или очередь TX полна (EAGAIN, ENOBUFS).
    kOpenFailed, ///< socket() не создал дескриптор.
    kBindFailed, ///< Нет такого интерфейса или bind() не прошёл.
    kSendFailed, ///< write() оборвался не по сигналу и не из-за полной очереди.
    kRecvFailed, ///< poll() или read() с ошибкой. Сигнал и пустой сокет сюда не входят.
};

/**
 * @brief Текст кода для журнала.
 * @param result Код операции.
 * @return Вид на строковый литерал. Незнакомый код даёт "unknown can result".
 */
[[nodiscard]] constexpr std::string_view toString(CanResult result) noexcept {
    switch (result) {
    case CanResult::kOk:
        return "ok";
    case CanResult::kInvalidConfig:
        return "invalid config";
    case CanResult::kNotOpen:
        return "not open";
    case CanResult::kTimeout:
        return "timeout";
    case CanResult::kOpenFailed:
        return "open failed";
    case CanResult::kBindFailed:
        return "bind failed";
    case CanResult::kSendFailed:
        return "send failed";
    case CanResult::kRecvFailed:
        return "recv failed";
    }
    return "unknown can result";
}

} // namespace linux_io::can
