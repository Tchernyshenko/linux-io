// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file can_driver.hpp
 * @brief Клиент Linux SocketCAN, классический CAN.
 *
 * Своего потока приёма нет: receive() зовёт вызывающий.
 * Сокет создаётся с O_NONBLOCK, поэтому send() не ждёт ACK шины.
 * Замок держит жизнь дескриптора и сами read/write. poll() идёт без замка.
 * receive(), уже стоящий в poll(), вернёт kNotOpen, если сокет сменили,
 * в том числе когда ядро выдало тот же номер дескриптора. disconnect() ожидание
 * не прерывает: kNotOpen приходит, когда poll() завершится кадром или по таймауту.
 */

#pragma once

#include "can/can_frame.hpp"
#include "can/can_result.hpp"
#include "linux_io/unique_fd.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace linux_io::can {

/**
 * @brief Имя интерфейса SocketCAN.
 */
struct CanConfig {
    std::string interface{"can1"}; ///< Например "can1". Пустое имя и длина от IFNAMSIZ — kInvalidConfig.
};

/**
 * @brief Сокет RAW классического CAN на одном интерфейсе.
 */
class CanDriver final {
public:
    /** @brief Запоминает интерфейс. Сокет открывается в connect(). */
    explicit CanDriver(CanConfig config);

    ~CanDriver();

    CanDriver(const CanDriver&) = delete;
    CanDriver& operator=(const CanDriver&) = delete;
    CanDriver(CanDriver&&) = delete;
    CanDriver& operator=(CanDriver&&) = delete;

    /**
     * @brief Открывает сокет и привязывает его к интерфейсу.
     *
     * Повторный вызов, пока сокет открыт, возвращает kOk и новый сокет не создаёт.
     */
    [[nodiscard]] CanResult connect();

    /** @brief Закрывает сокет. Поколение сдвигается и на уже закрытом сокете. */
    void disconnect();

    /** @brief true, пока дескриптор сокета открыт. */
    [[nodiscard]] bool isOpen() const noexcept;

    /**
     * @brief Кладёт кадр в сокет. dlc больше 8 — kInvalidConfig.
     *
     * Идентификатор обрезается до 11 или 29 бит. EINTR повторяется: кадр ещё не в очереди.
     * Полная очередь TX (EAGAIN или ENOBUFS) — kTimeout, не обрыв сокета.
     */
    [[nodiscard]] CanResult send(const CanFrame& frame);

    /**
     * @brief Ждёт один кадр не дольше @p timeout_ms. Отрицательный timeout ждёт без дедлайна.
     *
     * poll() замок не держит, поэтому send() в это время не стоит. poll() вызывается
     * всегда хотя бы один раз, поэтому кадр, уже лежащий в очереди, отдаётся и при timeout_ms 0 или 1.
     * Если за ожидание сокет закрыли или открыли заново, результат — kNotOpen
     * (и по таймауту, после окончания ожидания), и @p out_frame не меняется.
     * EINTR и EAGAIN после POLLIN не съедают остаток дедлайна.
     */
    [[nodiscard]] CanResult receive(CanFrame& out_frame, int timeout_ms);

    /**
     * @brief errno последней операции, которая его записала.
     *
     * connect() и send() пишут 0 в момент своего успеха и errno при сбое системного вызова.
     * receive() пишет errno только при своём сбое и чужое значение не стирает.
     * kTimeout из-за полной очереди оставляет ENOBUFS или EAGAIN. Истёкший poll() поле не меняет.
     * Надёжно читать сразу после своего вызова.
     */
    [[nodiscard]] int lastErrno() const noexcept;

    /** @brief Имя интерфейса из конфига. Строка живёт, пока жив драйвер. */
    [[nodiscard]] std::string_view interface() const noexcept;

private:
    CanConfig m_config;
    UniqueFd m_fd;
    std::uint32_t m_generation{0}; ///< Растёт на каждом connect() и disconnect(). receive() сверяет его после poll().
    mutable std::mutex m_io_mutex;    ///< Жизнь дескриптора, read и write. poll() снаружи.
    std::atomic<int> m_last_errno{0}; ///< errno последнего сбоя. Пишется и из poll(), поэтому атом, не поле под замком.
};

} // namespace linux_io::can
