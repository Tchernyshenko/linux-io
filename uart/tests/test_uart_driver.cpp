// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "uart/uart_driver.hpp"
#include "unit_test/harness.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string>
#include <termios.h>
#include <thread>
#include <unistd.h>

using namespace linux_io::uart;

namespace {

struct Pty {
    int master{-1};
    std::string slave;

    Pty() {
        master = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
        if (master < 0) {
            return;
        }
        if (::grantpt(master) != 0 || ::unlockpt(master) != 0) {
            ::close(master);
            master = -1;
            return;
        }
        char name[64];
        if (::ptsname_r(master, name, sizeof(name)) != 0) {
            ::close(master);
            master = -1;
            return;
        }
        slave = name;
    }

    ~Pty() {
        if (master >= 0) {
            ::close(master);
        }
    }

    Pty(const Pty&) = delete;
    Pty& operator=(const Pty&) = delete;
};

std::atomic<int> g_eintr_polls{0};

bool readMaster(int fd, uint8_t* out, size_t size) {
    size_t got = 0;
    while (got < size) {
        pollfd poll_fd{};
        poll_fd.fd = fd;
        poll_fd.events = POLLIN;
        if (::poll(&poll_fd, 1, 200) <= 0) {
            return false;
        }
        const ssize_t n = ::read(fd, out + got, size - got);
        if (n <= 0) {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

extern "C" int __real_poll(pollfd* fds, nfds_t nfds, int timeout);

extern "C" int __wrap_poll(pollfd* fds, nfds_t nfds, int timeout) {
    if (g_eintr_polls.load() > 0) {
        g_eintr_polls.fetch_sub(1);
        errno = EINTR;
        return -1;
    }
    return __real_poll(fds, nfds, timeout);
}

// Порядок кейсов повторяет uart_driver.cpp: connect (baud/open/termios),
// disconnect/isOpen, send, receive, receiveExact, flush, device/baudRate.

TEST_CASE("UartDriver: пустой порт или чужая скорость → InvalidConfig", "[uart_driver]") {
    UartDriver empty(UartConfig{"", 115200});
    REQUIRE(empty.device().empty());
    REQUIRE(empty.baudRate() == 115200);
    REQUIRE(empty.connect() == UartResult::kInvalidConfig);
    REQUIRE(!empty.isOpen());

    UartDriver bad_baud(UartConfig{"/dev/ttyS0", 12345});
    REQUIRE(bad_baud.connect() == UartResult::kInvalidConfig);
    REQUIRE(!bad_baud.isOpen());

    UartDriver zero_baud(UartConfig{"/dev/ttyS0", 0});
    REQUIRE(zero_baud.connect() == UartResult::kInvalidConfig);
}

TEST_CASE("UartDriver: отсутствующий узел → OpenFailed", "[uart_driver]") {
    UartDriver driver(UartConfig{"/tmp/uart-does-not-exist-everest", 9600});
    REQUIRE(driver.connect() == UartResult::kOpenFailed);
    REQUIRE(!driver.isOpen());
}

TEST_CASE("UartDriver: обычный файл → ConfigureFailed и порт закрыт", "[uart_driver]") {
    char path[] = "/tmp/uart-not-tty-XXXXXX";
    const int fd = ::mkstemp(path);
    REQUIRE(fd >= 0);
    ::close(fd);

    UartDriver driver(UartConfig{path, 9600});
    REQUIRE(driver.connect() == UartResult::kConfigureFailed);
    REQUIRE(!driver.isOpen());
    ::unlink(path);
}

TEST_CASE("UartDriver: штатные скорости открывают PTY", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);

    const int bauds[] = {9600, 19200, 38400, 57600, 115200, 230400};
    for (int baud : bauds) {
        UartDriver driver(UartConfig{pty.slave, baud});
        REQUIRE(driver.connect() == UartResult::kOk);
        REQUIRE(driver.isOpen());
        REQUIRE(driver.baudRate() == baud);
        driver.disconnect();
        REQUIRE(!driver.isOpen());
    }
}

TEST_CASE("UartDriver: connect ставит raw 8N1", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);

    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    const int peek = ::open(pty.slave.c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
    REQUIRE(peek >= 0);
    termios tty{};
    REQUIRE(::tcgetattr(peek, &tty) == 0);
    ::close(peek);

    REQUIRE((tty.c_cflag & CSIZE) == CS8);
    REQUIRE((tty.c_cflag & PARENB) == 0);
    REQUIRE((tty.c_cflag & CSTOPB) == 0);
    REQUIRE((tty.c_cflag & CLOCAL) != 0);
    REQUIRE((tty.c_cflag & CREAD) != 0);
    REQUIRE((tty.c_lflag & (ICANON | ECHO | ECHOE | ISIG)) == 0);
    REQUIRE((tty.c_iflag & (IXON | IXOFF | IXANY | ICRNL)) == 0);
    REQUIRE((tty.c_oflag & OPOST) == 0);
    REQUIRE(tty.c_cc[VMIN] == 0);
    REQUIRE(tty.c_cc[VTIME] == 0);
    REQUIRE(::cfgetospeed(&tty) == B115200);
    REQUIRE(::cfgetispeed(&tty) == B115200);
}

TEST_CASE("UartDriver: повторный connect и disconnect идемпотентны", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);

    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(!driver.isOpen());
    driver.disconnect();
    REQUIRE(!driver.isOpen());

    REQUIRE(driver.connect() == UartResult::kOk);
    REQUIRE(driver.connect() == UartResult::kOk);
    REQUIRE(driver.isOpen());

    driver.disconnect();
    REQUIRE(!driver.isOpen());
    driver.disconnect();
    REQUIRE(!driver.isOpen());
}

TEST_CASE("UartDriver: send отвергает пустой буфер и закрытый порт", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});

    const uint8_t payload[] = {0x01};
    REQUIRE(driver.send(nullptr, 1) == UartResult::kInvalidConfig);
    REQUIRE(driver.send(payload, 0) == UartResult::kInvalidConfig);
    REQUIRE(driver.send(payload, sizeof(payload)) == UartResult::kNotOpen);

    REQUIRE(driver.connect() == UartResult::kOk);
    REQUIRE(driver.send(nullptr, 1) == UartResult::kInvalidConfig);
    REQUIRE(driver.send(payload, 0) == UartResult::kInvalidConfig);
}

TEST_CASE("UartDriver: send доходит до master без изменений", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    const uint8_t payload[] = {0x11, 0x22, 0x33, 0x44};
    REQUIRE(driver.send(payload, sizeof(payload)) == UartResult::kOk);

    std::array<uint8_t, 4> got{};
    REQUIRE(readMaster(pty.master, got.data(), got.size()));
    REQUIRE(std::memcmp(got.data(), payload, got.size()) == 0);
}

TEST_CASE("UartDriver: receive отвергает аргументы и закрытый порт", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});

    std::array<uint8_t, 2> out{};
    size_t actual = 7;
    REQUIRE(driver.receive(nullptr, out.size(), actual, 10) == UartResult::kInvalidConfig);
    REQUIRE(actual == 0);
    actual = 7;
    REQUIRE(driver.receive(out.data(), 0, actual, 10) == UartResult::kInvalidConfig);
    REQUIRE(actual == 0);
    actual = 7;
    REQUIRE(driver.receive(out.data(), out.size(), actual, -1) == UartResult::kInvalidConfig);
    REQUIRE(actual == 0);

    actual = 7;
    REQUIRE(driver.receive(out.data(), out.size(), actual, 10) == UartResult::kNotOpen);
    REQUIRE(actual == 0);
}

TEST_CASE("UartDriver: receive возвращает то, что записал master", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    const uint8_t payload[] = {0xA1, 0xA2, 0xA3, 0xA4};
    REQUIRE(::write(pty.master, payload, sizeof(payload)) == static_cast<ssize_t>(sizeof(payload)));

    std::array<uint8_t, 2> out{};
    size_t actual = 0;
    REQUIRE(driver.receive(out.data(), out.size(), actual, 200) == UartResult::kOk);
    REQUIRE(actual == 2);
    REQUIRE(out[0] == 0xA1);
    REQUIRE(out[1] == 0xA2);

    actual = 0;
    REQUIRE(driver.receive(out.data(), out.size(), actual, 0) == UartResult::kOk);
    REQUIRE(actual == 2);
    REQUIRE(out[0] == 0xA3);
    REQUIRE(out[1] == 0xA4);
}

TEST_CASE("UartDriver: receive на пустом порте упирается в таймаут", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    std::array<uint8_t, 4> out{1, 2, 3, 4};
    size_t actual = 9;
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(driver.receive(out.data(), out.size(), actual, 40) == UartResult::kTimeout);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    REQUIRE(actual == 0);
    REQUIRE(elapsed >= std::chrono::milliseconds(30));
    REQUIRE(elapsed < std::chrono::milliseconds(400));
}

TEST_CASE("UartDriver: закрытый master — receive даёт timeout, буфер не заполнен", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    REQUIRE(::close(pty.master) == 0);
    pty.master = -1;

    std::array<uint8_t, 2> out{0xAB, 0xCD};
    size_t actual = 5;
    // poll видит POLLIN вместе с HUP, read возвращает 0. Это timeout, не обрыв.
    REQUIRE(driver.receive(out.data(), out.size(), actual, 100) == UartResult::kTimeout);
    REQUIRE(actual == 0);
    REQUIRE(out[0] == 0xAB);
    REQUIRE(out[1] == 0xCD);
}

TEST_CASE("UartDriver: receiveExact отвергает аргументы и закрытый порт", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});

    std::array<uint8_t, 2> out{};
    REQUIRE(driver.receiveExact(nullptr, out.size(), 10) == UartResult::kInvalidConfig);
    REQUIRE(driver.receiveExact(out.data(), 0, 10) == UartResult::kInvalidConfig);
    REQUIRE(driver.receiveExact(out.data(), out.size(), -1) == UartResult::kInvalidConfig);
    REQUIRE(driver.receiveExact(out.data(), out.size(), 10) == UartResult::kNotOpen);
}

TEST_CASE("UartDriver: EINTR не обрывает receiveExact, пока дедлайн не вышел", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    const uint8_t payload[] = {0x11, 0x22, 0x33, 0x44};
    REQUIRE(::write(pty.master, payload, sizeof(payload)) == static_cast<ssize_t>(sizeof(payload)));

    g_eintr_polls.store(1);
    std::array<uint8_t, 4> out{};
    const UartResult result = driver.receiveExact(out.data(), out.size(), 80);
    REQUIRE(result == UartResult::kOk);
    REQUIRE(std::memcmp(out.data(), payload, out.size()) == 0);
}

TEST_CASE("UartDriver: receiveExact собирает кадр из двух кусков", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    std::thread writer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        (void)::write(pty.master, "ab", 2);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        (void)::write(pty.master, "cd", 2);
    });

    std::array<uint8_t, 4> out{};
    const UartResult result = driver.receiveExact(out.data(), out.size(), 500);
    writer.join();

    REQUIRE(result == UartResult::kOk);
    REQUIRE(std::memcmp(out.data(), "abcd", out.size()) == 0);
}

TEST_CASE("UartDriver: receiveExact обрывается по дедлайну на недоборе", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    REQUIRE(::write(pty.master, "Z", 1) == 1);

    std::array<uint8_t, 4> out{};
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(driver.receiveExact(out.data(), out.size(), 40) == UartResult::kTimeout);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    REQUIRE(out[0] == 'Z');
    REQUIRE(elapsed >= std::chrono::milliseconds(30));
    REQUIRE(elapsed < std::chrono::milliseconds(400));
}

TEST_CASE("UartDriver: receiveExact с нулевым бюджетом сразу timeout", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    std::array<uint8_t, 1> out{0x5A};
    const auto t0 = std::chrono::steady_clock::now();
    REQUIRE(driver.receiveExact(out.data(), out.size(), 0) == UartResult::kTimeout);
    const auto elapsed = std::chrono::steady_clock::now() - t0;
    REQUIRE(out[0] == 0x5A);
    REQUIRE(elapsed < std::chrono::milliseconds(200));
}

TEST_CASE("UartDriver: flush на закрытом порте ничего не делает", "[uart_driver]") {
    UartDriver driver(UartConfig{"/dev/ttyS0", 115200});
    driver.flush();
    REQUIRE(!driver.isOpen());
}

TEST_CASE("UartDriver: flush выбрасывает уже принятые байты", "[uart_driver]") {
    Pty pty;
    REQUIRE(pty.master >= 0);
    UartDriver driver(UartConfig{pty.slave, 115200});
    REQUIRE(driver.connect() == UartResult::kOk);

    const uint8_t payload[] = {'W', 'X', 'Y', 'Z'};
    REQUIRE(::write(pty.master, payload, sizeof(payload)) == static_cast<ssize_t>(sizeof(payload)));

    uint8_t one = 0;
    size_t actual = 0;
    REQUIRE(driver.receive(&one, 1, actual, 200) == UartResult::kOk);
    REQUIRE(one == 'W');

    driver.flush();

    std::array<uint8_t, 4> out{};
    actual = 9;
    REQUIRE(driver.receive(out.data(), out.size(), actual, 40) == UartResult::kTimeout);
    REQUIRE(actual == 0);
}

TEST_CASE("UartDriver: device и baudRate отдают конфиг до открытия", "[uart_driver]") {
    const UartDriver driver(UartConfig{"/dev/ttyS3", 57600});
    REQUIRE(driver.device() == "/dev/ttyS3");
    REQUIRE(driver.baudRate() == 57600);
    REQUIRE(!driver.isOpen());
}
