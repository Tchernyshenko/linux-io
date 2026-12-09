// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file uart_transport.hpp
 * @brief Поток байт для UartDriver и тестовой подделки.
 *
 * Кадра протокола здесь нет: send и receive переносят сырые байты.
 */

#pragma once

#include "uart/uart_result.hpp"

#include <cstddef>
#include <cstdint>

namespace linux_io::uart {

/**
 * @brief Порт, который можно подменить в тесте, не открывая TTY.
 */
class UartTransport {
public:
    virtual ~UartTransport() = default;

    /** @brief Открывает порт. Повторный вызов зависит от реализации. */
    [[nodiscard]] virtual UartResult connect() = 0;

    /** @brief Закрывает порт. */
    virtual void disconnect() = 0;

    /** @brief true, пока порт открыт. */
    [[nodiscard]] virtual bool isOpen() const noexcept = 0;

    /**
     * @brief Пишет @p size байт из @p data.
     * @return kOk, когда ушёл весь буфер.
     */
    [[nodiscard]] virtual UartResult send(const uint8_t* data, size_t size) = 0;

    /**
     * @brief Читает не больше @p max_size байт и ждёт не дольше @p timeout_ms.
     * @param actual_size Сколько байт легло в @p out_data. На таймауте и ошибке — 0.
     */
    [[nodiscard]] virtual UartResult
    receive(uint8_t* out_data, size_t max_size, size_t& actual_size, int timeout_ms) = 0;

    /**
     * @brief Читает ровно @p size байт. Один дедлайн на весь вызов, не на каждый кусок.
     */
    [[nodiscard]] virtual UartResult receiveExact(uint8_t* out_data, size_t size, int timeout_ms) = 0;

    /** @brief Выбрасывает уже принятое и ещё не отданное. На закрытом порте пусто. */
    virtual void flush() = 0;
};

} // namespace linux_io::uart
