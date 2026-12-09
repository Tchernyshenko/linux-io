// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "can/can_driver.hpp"
#include "unit_test/harness.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <mutex>
#include <net/if.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace linux_io::can;

namespace {

std::mutex g_mu;
std::condition_variable g_cv;
std::atomic<bool> g_block_poll{false};
bool g_poll_entered{false};
std::atomic<bool> g_release_poll{false};

int g_socket_calls{0};
int g_last_socket{-1};
int g_reuse_fd{-1};
bool g_inject_read{false};
int g_read_calls{0};
can_frame g_written{};
int g_write_calls{0};
int g_socket_fail{0};
int g_ioctl_fail{0};
int g_bind_fail{0};
int g_poll_force{-999};    ///< -999 — обёртка poll ведёт себя как раньше.
int g_write_errno{0};
int g_write_eintr_left{0}; ///< Сколько write подряд вернут EINTR, затем обычный путь.
int g_write_short{-1};     ///< -1 — write отдаёт целый кадр.
int g_read_errno{0};
int g_read_eintr_left{0};  ///< Сколько read подряд вернут EINTR, затем обычный путь.
int g_read_eagain_left{0}; ///< Сколько read подряд вернут EAGAIN, затем обычный путь.
int g_read_short{-1};      ///< -1 — read отдаёт вложенный кадр или зовёт ядро.
std::uint32_t g_read_id{0x123};
unsigned g_read_dlc{1};
std::uint8_t g_read_data0{0xAB};
bool g_read_extended{false};
bool g_read_rtr{false};

void resetMock() {
    g_block_poll.store(false);
    g_release_poll.store(false);
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_poll_entered = false;
    }
    g_socket_calls = 0;
    g_last_socket = -1;
    g_reuse_fd = -1;
    g_inject_read = false;
    g_read_calls = 0;
    g_written = {};
    g_write_calls = 0;
    g_socket_fail = 0;
    g_ioctl_fail = 0;
    g_bind_fail = 0;
    g_poll_force = -999;
    g_write_errno = 0;
    g_write_eintr_left = 0;
    g_write_short = -1;
    g_read_errno = 0;
    g_read_eintr_left = 0;
    g_read_eagain_left = 0;
    g_read_short = -1;
    g_read_id = 0x123;
    g_read_dlc = 1;
    g_read_data0 = 0xAB;
    g_read_extended = false;
    g_read_rtr = false;
}

CanFrame sampleFrame() {
    CanFrame frame;
    frame.id = 0x123;
    frame.dlc = 1;
    frame.data[0] = 0xAB;
    return frame;
}

} // namespace

extern "C" int __real_socket(int domain, int type, int protocol);
extern "C" int __real_ioctl(int fd, unsigned long request, ...);
extern "C" ssize_t __real_read(int fd, void* buf, size_t count);
extern "C" ssize_t __real_write(int fd, const void* buf, size_t count);

extern "C" int __wrap_socket(int domain, int type, int protocol) {
    ++g_socket_calls;
    if (g_socket_fail) {
        errno = EMFILE;
        return -1;
    }
    const int opened = __real_socket(domain, type, protocol);
    if (opened < 0) {
        return -1;
    }
    int fd = opened;
    if (g_reuse_fd >= 0) {
        if (::dup2(opened, g_reuse_fd) < 0) {
            ::close(opened);
            return -1;
        }
        if (opened != g_reuse_fd) {
            ::close(opened);
        }
        fd = g_reuse_fd;
        g_reuse_fd = -1;
    }
    g_last_socket = fd;
    return fd;
}

extern "C" int __wrap_ioctl(int fd, unsigned long request, ...) {
    va_list args;
    va_start(args, request);
    void* arg = va_arg(args, void*);
    va_end(args);
    if (request == SIOCGIFINDEX) {
        if (g_ioctl_fail) {
            errno = ENODEV;
            return -1;
        }
        auto* ifr = static_cast<ifreq*>(arg);
        ifr->ifr_ifindex = 1;
        (void)fd;
        return 0;
    }
    return __real_ioctl(fd, request, arg);
}

extern "C" int __wrap_bind(int fd, const sockaddr* addr, socklen_t len) {
    (void)fd;
    (void)addr;
    (void)len;
    if (g_bind_fail) {
        errno = ENODEV;
        return -1;
    }
    return 0;
}

extern "C" int __wrap_poll(pollfd* fds, nfds_t nfds, int timeout) {
    (void)timeout;
    if (g_block_poll.exchange(false)) {
        {
            std::lock_guard<std::mutex> lock(g_mu);
            g_poll_entered = true;
        }
        g_cv.notify_all();
        std::unique_lock<std::mutex> lock(g_mu);
        (void)g_cv.wait_for(lock, std::chrono::milliseconds(500), [] { return g_release_poll.load(); });
    }
    if (g_poll_force != -999) {
        if (g_poll_force < 0) {
            errno = EIO;
        }
        return g_poll_force;
    }
    if (nfds > 0 && fds != nullptr) {
        fds[0].revents = POLLIN;
    }
    return 1;
}

extern "C" ssize_t __wrap_read(int fd, void* buf, size_t count) {
    if (g_read_eintr_left > 0) {
        --g_read_eintr_left;
        errno = EINTR;
        ++g_read_calls;
        return -1;
    }
    if (g_read_eagain_left > 0) {
        --g_read_eagain_left;
        errno = EAGAIN;
        ++g_read_calls;
        return -1;
    }
    if (g_read_errno != 0) {
        errno = g_read_errno;
        ++g_read_calls;
        return -1;
    }
    if (g_read_short >= 0) {
        ++g_read_calls;
        return g_read_short;
    }
    if (g_inject_read && count >= sizeof(can_frame)) {
        ++g_read_calls;
        can_frame frame{};
        frame.can_id = g_read_id & (g_read_extended ? CAN_EFF_MASK : CAN_SFF_MASK);
        if (g_read_extended) {
            frame.can_id |= CAN_EFF_FLAG;
        }
        if (g_read_rtr) {
            frame.can_id |= CAN_RTR_FLAG;
        }
        frame.can_dlc = static_cast<__u8>(g_read_dlc);
        frame.data[0] = g_read_data0;
        frame.data[7] = 0x7F;
        std::memcpy(buf, &frame, sizeof(frame));
        (void)fd;
        return static_cast<ssize_t>(sizeof(frame));
    }
    return __real_read(fd, buf, count);
}

extern "C" ssize_t __wrap_write(int fd, const void* buf, size_t count) {
    if (count == sizeof(can_frame)) {
        if (g_write_eintr_left > 0) {
            --g_write_eintr_left;
            errno = EINTR;
            ++g_write_calls;
            return -1;
        }
        if (g_write_errno != 0) {
            errno = g_write_errno;
            ++g_write_calls;
            return -1;
        }
        if (g_write_short >= 0) {
            ++g_write_calls;
            return g_write_short;
        }
        std::memcpy(&g_written, buf, sizeof(can_frame));
        ++g_write_calls;
        (void)fd;
        return static_cast<ssize_t>(count);
    }
    return __real_write(fd, buf, count);
}

TEST_CASE("CanDriver: пустое или длинное имя — InvalidConfig без сокета", "[can]") {
    resetMock();
    CanDriver empty(CanConfig{""});
    REQUIRE(empty.connect() == CanResult::kInvalidConfig);
    REQUIRE(!empty.isOpen());

    CanDriver long_name(CanConfig{std::string(IFNAMSIZ, 'x')});
    REQUIRE(long_name.connect() == CanResult::kInvalidConfig);
    REQUIRE(g_socket_calls == 0);
}

TEST_CASE("CanDriver: send и receive до connect — NotOpen", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    CanFrame frame = sampleFrame();
    REQUIRE(driver.send(frame) == CanResult::kNotOpen);
    REQUIRE(driver.receive(frame, 10) == CanResult::kNotOpen);
    REQUIRE(g_write_calls == 0);
}

TEST_CASE("CanDriver: dlc больше 8 — InvalidConfig", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);
    CanFrame frame = sampleFrame();
    frame.dlc = 9;
    REQUIRE(driver.send(frame) == CanResult::kInvalidConfig);
    REQUIRE(g_write_calls == 0);
}

TEST_CASE("CanDriver: receive читает кадр, повторный connect сокет не открывает", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);
    const int sockets = g_socket_calls;
    REQUIRE(driver.connect() == CanResult::kOk);
    REQUIRE(g_socket_calls == sockets);

    CanFrame frame;
    frame.id = 1;
    REQUIRE(driver.receive(frame, 20) == CanResult::kOk);
    REQUIRE(frame.id == 0x123);
    REQUIRE(!frame.extended);
    REQUIRE(!frame.rtr);
    REQUIRE(frame.dlc == 1);
    REQUIRE(frame.data[0] == 0xAB);
}

TEST_CASE("CanDriver: send не ждёт receive, который стоит в poll", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_block_poll.store(true);
    CanFrame received;
    std::thread reader([&] { (void)driver.receive(received, 400); });

    bool entered = false;
    {
        std::unique_lock<std::mutex> lock(g_mu);
        entered = g_cv.wait_for(lock, std::chrono::milliseconds(200), [] { return g_poll_entered; });
    }

    std::atomic<bool> sent{false};
    std::thread sender([&] {
        const CanResult result = driver.send(sampleFrame());
        sent.store(result == CanResult::kOk);
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(80);
    while (!sent.load() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    const bool fast = sent.load();
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_release_poll.store(true);
    }
    g_cv.notify_all();
    sender.join();
    reader.join();

    REQUIRE(entered);
    REQUIRE(fast);
}

TEST_CASE("CanDriver: receive после смены сокета с тем же номером — NotOpen", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_block_poll.store(true);
    CanResult result = CanResult::kOk;
    std::thread reader([&] {
        CanFrame frame;
        result = driver.receive(frame, 400);
    });

    bool entered = false;
    {
        std::unique_lock<std::mutex> lock(g_mu);
        entered = g_cv.wait_for(lock, std::chrono::milliseconds(200), [] { return g_poll_entered; });
    }
    const int previous = g_last_socket;
    driver.disconnect();
    g_reuse_fd = previous;
    REQUIRE(driver.connect() == CanResult::kOk);
    REQUIRE(g_last_socket == previous);

    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_release_poll.store(true);
    }
    g_cv.notify_all();
    reader.join();

    if (!entered) {
        throw unit_test::RequireFailed("receive не дошёл до poll");
    }
    REQUIRE(result == CanResult::kNotOpen);
}

TEST_CASE("CanDriver: имя длины IFNAMSIZ-1 открывается, interface отдаёт его как есть", "[can]") {
    resetMock();
    const std::string name(IFNAMSIZ - 1, 'c');
    CanDriver driver(CanConfig{name});
    REQUIRE(driver.interface() == name);
    REQUIRE(driver.connect() == CanResult::kOk);
    REQUIRE(driver.isOpen());
    REQUIRE(g_socket_calls == 1);
}

TEST_CASE("CanDriver: отказ socket — OpenFailed, отказ индекса или bind — BindFailed", "[can]") {
    resetMock();
    g_socket_fail = 1;
    CanDriver no_socket(CanConfig{"can1"});
    REQUIRE(no_socket.connect() == CanResult::kOpenFailed);
    REQUIRE(!no_socket.isOpen());
    REQUIRE(no_socket.lastErrno() == EMFILE);

    resetMock();
    g_ioctl_fail = 1;
    CanDriver no_index(CanConfig{"can1"});
    REQUIRE(no_index.connect() == CanResult::kBindFailed);
    REQUIRE(!no_index.isOpen());
    REQUIRE(no_index.lastErrno() == ENODEV);

    resetMock();
    g_bind_fail = 1;
    CanDriver no_bind(CanConfig{"can1"});
    REQUIRE(no_bind.connect() == CanResult::kBindFailed);
    REQUIRE(!no_bind.isOpen());
    REQUIRE(no_bind.lastErrno() == ENODEV);
}

TEST_CASE("CanDriver: send маскирует id и ставит флаги EFF и RTR", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);
    REQUIRE(driver.interface() == "can1");

    CanFrame standard;
    standard.id = 0x1FFFFFFF;
    standard.dlc = 8;
    for (std::uint8_t i = 0; i < 8; ++i) {
        standard.data[i] = static_cast<std::uint8_t>(i + 1);
    }
    REQUIRE(driver.send(standard) == CanResult::kOk);
    REQUIRE((g_written.can_id & CAN_EFF_FLAG) == 0);
    REQUIRE((g_written.can_id & CAN_RTR_FLAG) == 0);
    REQUIRE((g_written.can_id & CAN_SFF_MASK) == (0x1FFFFFFFu & CAN_SFF_MASK));
    REQUIRE(g_written.can_dlc == 8);
    REQUIRE(g_written.data[0] == 1);
    REQUIRE(g_written.data[7] == 8);

    CanFrame extended;
    extended.id = 0x18FF50E5;
    extended.extended = true;
    extended.rtr = true;
    extended.dlc = 0;
    REQUIRE(driver.send(extended) == CanResult::kOk);
    REQUIRE((g_written.can_id & CAN_EFF_FLAG) != 0);
    REQUIRE((g_written.can_id & CAN_RTR_FLAG) != 0);
    REQUIRE((g_written.can_id & CAN_EFF_MASK) == 0x18FF50E5u);
    REQUIRE(g_written.can_dlc == 0);
}

TEST_CASE("CanDriver: send при EAGAIN — Timeout, короткий write — SendFailed", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_write_errno = EAGAIN;
    REQUIRE(driver.send(sampleFrame()) == CanResult::kTimeout);
    REQUIRE(driver.lastErrno() == EAGAIN);

    g_write_errno = ENOBUFS;
    REQUIRE(driver.send(sampleFrame()) == CanResult::kTimeout);
    REQUIRE(driver.lastErrno() == ENOBUFS);

    g_write_errno = 0;
    g_write_eintr_left = 1;
    const int calls_before_retry = g_write_calls;
    REQUIRE(driver.send(sampleFrame()) == CanResult::kOk);
    REQUIRE(g_write_calls == calls_before_retry + 2);
    REQUIRE(driver.lastErrno() == 0);

    g_write_short = 4;
    REQUIRE(driver.send(sampleFrame()) == CanResult::kSendFailed);
    REQUIRE(driver.lastErrno() == 0);
}

TEST_CASE("CanDriver: receive разбирает EFF, RTR и обрезает dlc до 8", "[can]") {
    resetMock();
    g_inject_read = true;
    g_read_extended = true;
    g_read_rtr = true;
    g_read_id = 0x1FFFFFFF;
    g_read_dlc = 12;
    g_read_data0 = 0x11;
    CanDriver driver(CanConfig{"can0"});
    REQUIRE(driver.connect() == CanResult::kOk);

    CanFrame frame;
    frame.id = 99;
    frame.extended = false;
    REQUIRE(driver.receive(frame, 10) == CanResult::kOk);
    REQUIRE(frame.extended);
    REQUIRE(frame.rtr);
    REQUIRE(frame.id == 0x1FFFFFFF);
    REQUIRE(frame.dlc == 8);
    REQUIRE(frame.data[0] == 0x11);
    REQUIRE(frame.data[7] == 0x7F);
}

TEST_CASE("CanDriver: poll и read отличают таймаут от обрыва кадра", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    CanFrame frame = sampleFrame();
    g_poll_force = 0;
    REQUIRE(driver.receive(frame, 10) == CanResult::kTimeout);
    REQUIRE(frame.id == 0x123);

    g_poll_force = -1;
    REQUIRE(driver.receive(frame, 10) == CanResult::kRecvFailed);
    REQUIRE(driver.lastErrno() == EIO);
    REQUIRE(frame.id == 0x123);

    g_poll_force = -999;
    g_read_errno = EAGAIN;
    REQUIRE(driver.receive(frame, 10) == CanResult::kTimeout);
    REQUIRE(driver.lastErrno() == EIO);

    g_read_errno = 0;
    g_read_short = 3;
    REQUIRE(driver.receive(frame, 10) == CanResult::kRecvFailed);
}

TEST_CASE("CanDriver: один EINTR или EAGAIN не обрывает receive, пока дедлайн жив", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_read_eintr_left = 1;
    CanFrame frame;
    REQUIRE(driver.receive(frame, 50) == CanResult::kOk);
    REQUIRE(frame.id == 0x123);
    REQUIRE(driver.lastErrno() == 0);
    REQUIRE(g_read_calls == 2);

    g_read_calls = 0;
    g_read_eagain_left = 1;
    frame = CanFrame{};
    REQUIRE(driver.receive(frame, 50) == CanResult::kOk);
    REQUIRE(frame.data[0] == 0xAB);
    REQUIRE(g_read_calls == 2);
    REQUIRE(driver.lastErrno() == 0);
}

TEST_CASE("CanDriver: receive(0) и receive(1) отдают кадр, уже лежащий в очереди", "[can]") {
    resetMock();
    g_inject_read = true;
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    for (const int timeout_ms : {0, 1}) {
        CanFrame frame;
        frame.id = 7;
        REQUIRE(driver.receive(frame, timeout_ms) == CanResult::kOk);
        REQUIRE(frame.id == 0x123);
        REQUIRE(frame.data[0] == 0xAB);
    }
    REQUIRE(g_read_calls == 2);
}

TEST_CASE("CanDriver: receive не стирает errno неудачи send", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_write_errno = ENOBUFS;
    REQUIRE(driver.send(sampleFrame()) == CanResult::kTimeout);
    REQUIRE(driver.lastErrno() == ENOBUFS);

    g_poll_force = 0;
    CanFrame frame;
    REQUIRE(driver.receive(frame, 10) == CanResult::kTimeout);
    REQUIRE(driver.lastErrno() == ENOBUFS);
}

TEST_CASE("CanDriver: таймаут после смены сокета — NotOpen, кадр не меняется", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);

    g_block_poll.store(true);
    CanResult result = CanResult::kOk;
    CanFrame frame;
    frame.id = 7;
    std::thread reader([&] { result = driver.receive(frame, 400); });

    bool entered = false;
    {
        std::unique_lock<std::mutex> lock(g_mu);
        entered = g_cv.wait_for(lock, std::chrono::milliseconds(200), [] { return g_poll_entered; });
    }
    driver.disconnect();
    g_poll_force = 0;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_release_poll.store(true);
    }
    g_cv.notify_all();
    reader.join();

    if (!entered) {
        throw unit_test::RequireFailed("receive не дошёл до poll");
    }
    REQUIRE(result == CanResult::kNotOpen);
    REQUIRE(frame.id == 7);
}

TEST_CASE("CanDriver: disconnect закрывает сокет и повторно его не открывает", "[can]") {
    resetMock();
    CanDriver driver(CanConfig{"can1"});
    REQUIRE(driver.connect() == CanResult::kOk);
    const int sockets = g_socket_calls;

    driver.disconnect();
    REQUIRE(!driver.isOpen());
    driver.disconnect();
    REQUIRE(g_socket_calls == sockets);
    REQUIRE(driver.send(sampleFrame()) == CanResult::kNotOpen);
}
