// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file uart_driver.cpp
 * @brief Открытие TTY, raw 8N1 и обмен с одним дедлайном на кадр.
 */

#include "uart/uart_driver.hpp"

#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <utility>

namespace linux_io::uart {
namespace {

/** @brief Скорость в константу termios. Чужое число — false: cfsetospeed принимает только ряд Bxxxx. */
[[nodiscard]] bool baudToSpeed(int baud_rate, speed_t& out_speed) noexcept {
    switch (baud_rate) {
    case 9600:
        out_speed = B9600;
        return true;
    case 19200:
        out_speed = B19200;
        return true;
    case 38400:
        out_speed = B38400;
        return true;
    case 57600:
        out_speed = B57600;
        return true;
    case 115200:
        out_speed = B115200;
        return true;
#ifdef B230400
    case 230400:
        out_speed = B230400;
        return true;
#endif
    default:
        return false;
    }
}

[[nodiscard]] int remainingTimeoutMs(std::chrono::steady_clock::time_point deadline) noexcept {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
        return 0;
    }
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
}

/**
 * @brief poll() до абсолютного дедлайна.
 *
 * EINTR — это сигнал, а не конец срока: ждём тот же дедлайн.
 */
[[nodiscard]] int pollUntil(pollfd& poll_fd, int timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const int left = remainingTimeoutMs(deadline);
        const int poll_result = ::poll(&poll_fd, 1, left);
        if (poll_result < 0 && errno == EINTR && left > 0) {
            continue;
        }
        if (poll_result < 0 && errno == EINTR) {
            return 0;
        }
        return poll_result;
    }
}

} // namespace

UartDriver::UartDriver(UartConfig config) : m_config(std::move(config)) {}

UartDriver::~UartDriver() {
    disconnect();
}

UartResult UartDriver::connect() {
    std::scoped_lock lock(m_io_mutex);
    return connectUnlocked();
}

UartResult UartDriver::connectUnlocked() {
    disconnectUnlocked();

    speed_t speed{};
    if (m_config.device.empty() || !baudToSpeed(m_config.baud_rate, speed)) {
        return UartResult::kInvalidConfig;
    }

    const int raw_fd = ::open(m_config.device.c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (raw_fd < 0) {
        return UartResult::kOpenFailed;
    }
    m_fd.reset(raw_fd);

    termios tty{};
    if (::tcgetattr(m_fd.get(), &tty) != 0) {
        disconnectUnlocked();
        return UartResult::kConfigureFailed;
    }

    ::cfsetospeed(&tty, speed);
    ::cfsetispeed(&tty, speed);

    // Сырой 8N1: без программной прокачки и без канонической обработки строк.
    tty.c_cflag &= static_cast<tcflag_t>(~(PARENB | CSTOPB | CSIZE));
    tty.c_cflag |= static_cast<tcflag_t>(CS8 | CLOCAL | CREAD);
    tty.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO | ECHOE | ISIG));
    tty.c_iflag &=
        static_cast<tcflag_t>(~(IXON | IXOFF | IXANY | IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL));
    tty.c_oflag &= static_cast<tcflag_t>(~OPOST);

    // Срок ждёт poll() в receiveUnlocked, а не VTIME. VMIN=0 отдаёт то, что уже лежит в буфере.
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (::tcsetattr(m_fd.get(), TCSANOW, &tty) != 0) {
        disconnectUnlocked();
        return UartResult::kConfigureFailed;
    }
    flushUnlocked();
    return UartResult::kOk;
}

void UartDriver::disconnect() {
    std::scoped_lock lock(m_io_mutex);
    disconnectUnlocked();
}

void UartDriver::disconnectUnlocked() {
    m_fd.reset();
}

bool UartDriver::isOpen() const noexcept {
    std::scoped_lock lock(m_io_mutex);
    return m_fd.valid();
}

UartResult UartDriver::send(const uint8_t* data, size_t size) {
    std::scoped_lock lock(m_io_mutex);
    if (data == nullptr || size == 0) {
        return UartResult::kInvalidConfig;
    }
    if (!m_fd.valid()) {
        return UartResult::kNotOpen;
    }
    return sendAllUnlocked(data, size);
}

UartResult UartDriver::sendAllUnlocked(const uint8_t* data, size_t size) {
    size_t written_total = 0;
    while (written_total < size) {
        const ssize_t written = ::write(m_fd.get(), data + written_total, size - written_total);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return UartResult::kSendFailed;
        }
        if (written == 0) {
            return UartResult::kSendFailed;
        }
        written_total += static_cast<size_t>(written);
    }
    return UartResult::kOk;
}

UartResult UartDriver::receive(uint8_t* out_data, size_t max_size, size_t& actual_size, int timeout_ms) {
    std::scoped_lock lock(m_io_mutex);
    return receiveUnlocked(out_data, max_size, actual_size, timeout_ms);
}

UartResult UartDriver::receiveUnlocked(uint8_t* out_data, size_t max_size, size_t& actual_size, int timeout_ms) {
    actual_size = 0;
    if (out_data == nullptr || max_size == 0 || timeout_ms < 0) {
        return UartResult::kInvalidConfig;
    }
    if (!m_fd.valid()) {
        return UartResult::kNotOpen;
    }

    pollfd poll_fd{};
    poll_fd.fd = m_fd.get();
    poll_fd.events = POLLIN;
    const int poll_result = pollUntil(poll_fd, timeout_ms);
    if (poll_result == 0) {
        return UartResult::kTimeout;
    }
    if (poll_result < 0) {
        if (errno == EINTR) {
            return UartResult::kTimeout;
        }
        return UartResult::kRecvFailed;
    }
    if ((poll_fd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (poll_fd.revents & POLLIN) == 0) {
        return UartResult::kRecvFailed;
    }

    const ssize_t bytes_read = ::read(m_fd.get(), out_data, max_size);
    if (bytes_read < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
            return UartResult::kTimeout;
        }
        return UartResult::kRecvFailed;
    }
    if (bytes_read == 0) {
        // Master PTY закрыт: read() вернул 0. Отдельного кода обрыва нет, это тот же timeout.
        return UartResult::kTimeout;
    }

    actual_size = static_cast<size_t>(bytes_read);
    return UartResult::kOk;
}

UartResult UartDriver::receiveExact(uint8_t* out_data, size_t size, int timeout_ms) {
    std::scoped_lock lock(m_io_mutex);
    if (out_data == nullptr || size == 0 || timeout_ms < 0) {
        return UartResult::kInvalidConfig;
    }
    if (!m_fd.valid()) {
        return UartResult::kNotOpen;
    }

    // Один дедлайн на весь кадр, как у TcpDriver::receiveExact. Кусок дедлайн не обновляет.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    size_t got = 0;
    while (got < size) {
        size_t chunk = 0;
        const auto result = receiveUnlocked(out_data + got, size - got, chunk, remainingTimeoutMs(deadline));
        if (result != UartResult::kOk) {
            return result;
        }
        got += chunk;
    }
    return UartResult::kOk;
}

void UartDriver::flush() {
    std::scoped_lock lock(m_io_mutex);
    flushUnlocked();
}

void UartDriver::flushUnlocked() {
    if (m_fd.valid()) {
        ::tcflush(m_fd.get(), TCIOFLUSH);
    }
}

std::string_view UartDriver::device() const noexcept {
    return m_config.device;
}

int UartDriver::baudRate() const noexcept {
    return m_config.baud_rate;
}

} // namespace linux_io::uart
