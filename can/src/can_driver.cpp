// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file can_driver.cpp
 * @brief RAW-сокет SocketCAN: привязка к интерфейсу и классический кадр.
 */

#include "can/can_driver.hpp"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>

namespace linux_io::can {

CanDriver::CanDriver(CanConfig config) : m_config(std::move(config)) {}

CanDriver::~CanDriver() {
    disconnect();
}

CanResult CanDriver::connect() {
    std::scoped_lock lock(m_io_mutex);
    if (m_fd.valid()) {
        m_last_errno.store(0, std::memory_order_relaxed);
        return CanResult::kOk;
    }
    if (m_config.interface.empty() || m_config.interface.size() >= IFNAMSIZ) {
        return CanResult::kInvalidConfig;
    }

    // NONBLOCK: write не должен стоять, пока шина не подтвердит кадр (BMS ещё поднимается на A+).
    // CLOEXEC: сокет не должен утечь в дочерний процесс. Оба флага ставятся атомарно при создании.
    UniqueFd sock(::socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW));
    if (!sock.valid()) {
        m_last_errno.store(errno, std::memory_order_relaxed);
        return CanResult::kOpenFailed;
    }

    ifreq ifr{};
    std::strncpy(ifr.ifr_name, m_config.interface.c_str(), IFNAMSIZ - 1);
    if (::ioctl(sock.get(), SIOCGIFINDEX, &ifr) < 0) {
        // Деструктор закроет сокет и может затереть errno, поэтому номер сохраняем до return.
        m_last_errno.store(errno, std::memory_order_relaxed);
        return CanResult::kBindFailed;
    }

    sockaddr_can addr{};
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (::bind(sock.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        m_last_errno.store(errno, std::memory_order_relaxed);
        return CanResult::kBindFailed;
    }

    m_fd = std::move(sock);
    ++m_generation;
    m_last_errno.store(0, std::memory_order_relaxed);
    return CanResult::kOk;
}

void CanDriver::disconnect() {
    std::scoped_lock lock(m_io_mutex);
    m_fd.reset();
    ++m_generation;
}

bool CanDriver::isOpen() const noexcept {
    std::scoped_lock lock(m_io_mutex);
    return m_fd.valid();
}

CanResult CanDriver::send(const CanFrame& frame) {
    std::scoped_lock lock(m_io_mutex);
    if (!m_fd.valid()) {
        return CanResult::kNotOpen;
    }
    if (frame.dlc > 8) {
        return CanResult::kInvalidConfig;
    }

    ::can_frame wire{};
    // В can_id остаются 11 или 29 бит плюс флаги EFF и RTR. Лишние биты идентификатора отбрасываются.
    wire.can_id = frame.id & (frame.extended ? CAN_EFF_MASK : CAN_SFF_MASK);
    if (frame.extended) {
        wire.can_id |= CAN_EFF_FLAG;
    }
    if (frame.rtr) {
        wire.can_id |= CAN_RTR_FLAG;
    }
    wire.can_dlc = frame.dlc;
    std::memcpy(wire.data, frame.data.data(), frame.dlc);

    for (;;) {
        const ssize_t written = ::write(m_fd.get(), &wire, sizeof(wire));
        if (written == static_cast<ssize_t>(sizeof(wire))) {
            m_last_errno.store(0, std::memory_order_relaxed);
            return CanResult::kOk;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        const int err = errno;
        // Очередь TX SocketCAN полна как ENOBUFS, не как EAGAIN. Это повтор, не обрыв.
        if (written < 0 && (err == EAGAIN || err == EWOULDBLOCK || err == ENOBUFS)) {
            m_last_errno.store(err, std::memory_order_relaxed);
            return CanResult::kTimeout;
        }
        m_last_errno.store(written < 0 ? err : 0, std::memory_order_relaxed);
        return CanResult::kSendFailed;
    }
}

CanResult CanDriver::receive(CanFrame& out_frame, int timeout_ms) {
    // m_last_errno здесь не обнуляется: иначе приём в соседнем потоке стирал бы причину сбоя send().
    using Clock = std::chrono::steady_clock;
    const bool infinite = timeout_ms < 0;
    const auto deadline = Clock::now() + std::chrono::milliseconds(infinite ? 0 : timeout_ms);

    for (;;) {
        int fd = -1;
        std::uint32_t generation = 0;
        {
            std::scoped_lock lock(m_io_mutex);
            if (!m_fd.valid()) {
                return CanResult::kNotOpen;
            }
            fd = m_fd.get();
            generation = m_generation;
        }

        // Опрос выполняется всегда, минимум один раз: кадр, уже лежащий в очереди, отдаётся и при timeout_ms = 0.
        // Остаток округляется вверх, чтобы timeout_ms = 1 не превращался в 0 из-за прошедших микросекунд.
        int wait_ms = -1;
        if (!infinite) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()).count();
            wait_ms = left > 0 ? static_cast<int>(left) : 0;
        }

        // poll() без замка ввода-вывода: иначе send() стоял бы всё время ожидания кадра.
        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int poll_result = ::poll(&pfd, 1, wait_ms);
        if (poll_result < 0) {
            if (errno == EINTR) {
                continue; // дедлайн пересчитывается в начале витка
            }
            m_last_errno.store(errno, std::memory_order_relaxed);
            return CanResult::kRecvFailed;
        }

        std::scoped_lock lock(m_io_mutex);
        if (!m_fd.valid() || m_fd.get() != fd || m_generation != generation) {
            return CanResult::kNotOpen; // и по таймауту: сокет сменили, пока мы ждали
        }
        if (poll_result == 0) {
            return CanResult::kTimeout;
        }

        ::can_frame wire{};
        const ssize_t bytes_read = ::read(m_fd.get(), &wire, sizeof(wire));
        if (bytes_read < 0) {
            const int err = errno;
            // Сигнал или ложный POLLIN: кадр ещё в очереди, дедлайн вызова не сбрасываем.
            if (err == EINTR || err == EAGAIN || err == EWOULDBLOCK) {
                if (!infinite && Clock::now() >= deadline) {
                    return CanResult::kTimeout;
                }
                continue;
            }
            m_last_errno.store(err, std::memory_order_relaxed);
            return CanResult::kRecvFailed;
        }
        if (bytes_read != static_cast<ssize_t>(sizeof(wire))) {
            return CanResult::kRecvFailed;
        }

        out_frame = CanFrame{};
        out_frame.extended = (wire.can_id & CAN_EFF_FLAG) != 0;
        out_frame.rtr = (wire.can_id & CAN_RTR_FLAG) != 0;
        out_frame.id = wire.can_id & (out_frame.extended ? CAN_EFF_MASK : CAN_SFF_MASK);
        // Классический CAN несёт не больше 8 байт. Лишний dlc с шины обрезаем, чтобы не читать мимо data.
        out_frame.dlc = wire.can_dlc > 8 ? 8 : wire.can_dlc;
        std::memcpy(out_frame.data.data(), wire.data, out_frame.dlc);
        return CanResult::kOk;
    }
}

int CanDriver::lastErrno() const noexcept {
    return m_last_errno.load(std::memory_order_relaxed);
}

std::string_view CanDriver::interface() const noexcept {
    return m_config.interface;
}

} // namespace linux_io::can
