// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file unique_fd.hpp
 * @brief Единственный владелец POSIX-дескриптора.
 *
 * Копия запрещена. Деструктор закрывает номер. close() в Linux отпускает
 * дескриптор даже при EINTR, поэтому повторного close нет.
 * Один заголовок на все драйверы: тип лежит в linux_io, не в каждом драйвере.
 */

#pragma once

#include <unistd.h>

namespace linux_io {

/**
 * @brief RAII-обёртка одного файлового дескриптора.
 */
class UniqueFd {
public:
    /** @brief Пустой владелец, номер равен -1. */
    UniqueFd() noexcept = default;

    /** @brief Забирает @p fd себе. Закроет его деструктор или reset(). */
    explicit UniqueFd(int fd) noexcept : m_fd(fd) {}

    ~UniqueFd() {
        reset();
    }

    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;

    /** @brief Забирает номер у @p other. Источник остаётся пустым. */
    UniqueFd(UniqueFd&& other) noexcept : m_fd(other.m_fd) {
        other.m_fd = kInvalid;
    }

    /** @brief Закрывает свой номер и забирает чужой. Присваивание себе номер не теряет. */
    UniqueFd& operator=(UniqueFd&& other) noexcept {
        if (this != &other) {
            reset();
            m_fd = other.m_fd;
            other.m_fd = kInvalid;
        }
        return *this;
    }

    /** @brief Номер дескриптора или -1. */
    [[nodiscard]] int get() const noexcept {
        return m_fd;
    }

    /** @brief true, если номер неотрицательный. */
    [[nodiscard]] bool valid() const noexcept {
        return m_fd >= 0;
    }

    /** @brief То же, что valid(). */
    explicit operator bool() const noexcept {
        return valid();
    }

    /** @brief Отдаёт номер и оставляет владелец пустым. Дескриптор не закрывается. */
    int release() noexcept {
        const int fd = m_fd;
        m_fd = kInvalid;
        return fd;
    }

    /**
     * @brief Закрывает текущий номер и берёт @p new_fd.
     *
     * Тот же номер, что уже хранится, не закрывается. Иначе close() один раз.
     */
    void reset(int new_fd = kInvalid) noexcept {
        if (new_fd == m_fd) {
            return;
        }
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        m_fd = new_fd;
    }

private:
    static constexpr int kInvalid = -1; ///< Закрытый дескриптор.
    int m_fd{kInvalid};                 ///< Номер, которым владеет объект.
};

} // namespace linux_io
