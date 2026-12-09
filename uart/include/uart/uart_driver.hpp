// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file uart_driver.hpp
 * @brief POSIX TTY в raw 8N1, без кадра прикладного протокола.
 *
 * Своего потока приёма нет: receive() и receiveExact() зовёт вызывающий.
 * Один замок закрывает connect, send, receive, flush и disconnect.
 */

#pragma once

#include "linux_io/unique_fd.hpp"
#include "uart/uart_result.hpp"
#include "uart/uart_transport.hpp"

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace linux_io::uart {

/**
 * @brief Параметры узла TTY.
 */
struct UartConfig {
    std::string device;    ///< Путь узла, например "/dev/ttyS3".
    int baud_rate{115200}; ///< Скорость из ряда 9600, 19200, 38400, 57600, 115200, 230400.
};

/**
 * @brief Клиент последовательного порта.
 */
class UartDriver final : public UartTransport {
public:
    /** @brief Запоминает параметры. Порт открывается в connect(). */
    explicit UartDriver(UartConfig config);

    ~UartDriver() override;

    UartDriver(const UartDriver&) = delete;
    UartDriver& operator=(const UartDriver&) = delete;
    UartDriver(UartDriver&&) = delete;
    UartDriver& operator=(UartDriver&&) = delete;

    /**
     * @brief Открывает узел и ставит raw 8N1.
     *
     * Повторный вызов закрывает прежний дескриптор и открывает порт заново.
     */
    [[nodiscard]] UartResult connect() override;

    /** @brief Закрывает порт. Повторный вызов ничего не делает. */
    void disconnect() override;

    /** @brief true, пока дескриптор порта открыт. */
    [[nodiscard]] bool isOpen() const noexcept override;

    /** @brief Пишет весь буфер. nullptr и пустой размер — kInvalidConfig. */
    [[nodiscard]] UartResult send(const uint8_t* data, size_t size) override;

    /**
     * @brief Читает не больше @p max_size байт и ждёт не дольше @p timeout_ms.
     *
     * Ноль от read() (master PTY закрыт) — это kTimeout: отдельного кода обрыва нет.
     * @param actual_size Сколько байт легло в @p out_data. На таймауте и ошибке — 0.
     */
    [[nodiscard]] UartResult receive(uint8_t* out_data, size_t max_size, size_t& actual_size, int timeout_ms) override;

    /** @brief Читает ровно @p size байт. Один дедлайн на весь вызов, не на каждый кусок. */
    [[nodiscard]] UartResult receiveExact(uint8_t* out_data, size_t size, int timeout_ms) override;

    /** @brief Сбрасывает вход и выход драйвера TTY (TCIOFLUSH). На закрытом порте пусто. */
    void flush() override;

    /** @brief Путь из конфига. Строка живёт, пока жив драйвер. */
    [[nodiscard]] std::string_view device() const noexcept;

    /** @brief Скорость из конфига, в бодах. Из термина её обратно не читает. */
    [[nodiscard]] int baudRate() const noexcept;

private:
    UartResult connectUnlocked();
    void disconnectUnlocked();
    void flushUnlocked();
    [[nodiscard]] UartResult sendAllUnlocked(const uint8_t* data, size_t size);
    [[nodiscard]] UartResult receiveUnlocked(uint8_t* out_data, size_t max_size, size_t& actual_size, int timeout_ms);

    UartConfig m_config;
    UniqueFd m_fd;
    mutable std::mutex m_io_mutex; ///< connect, обмен и disconnect.
};

} // namespace linux_io::uart
