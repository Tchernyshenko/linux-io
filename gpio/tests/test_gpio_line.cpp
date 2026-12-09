// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "gpio/gpio_line.hpp"
#include "unit_test/harness.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>

using namespace linux_io::gpio;

namespace {

struct Mock {
    int open_calls{0};
    int open_errno{0};
    std::string path;

    int request_errno{0};
    bool bad_fd{false};
    unsigned flags{0};
    std::uint32_t offset{0};
    std::uint32_t lines{0};
    std::uint8_t default_value{0};
    char label[GPIO_MAX_NAME_SIZE]{};

    int set_calls{0};
    int last_set{-1};
    bool set_fail{false};
    bool get_fail{false};
    std::uint8_t value{0};
};

Mock g_mock;

std::mutex g_stall_mu;
std::condition_variable g_stall_cv;
std::atomic<bool> g_stall_next_set{false};
bool g_stalled{false};
bool g_release_stall{false};

void resetMock() {
    g_mock = {};
    g_stall_next_set.store(false);
    std::lock_guard<std::mutex> lock(g_stall_mu);
    g_stalled = false;
    g_release_stall = false;
}

int countFds() {
    int count = 0;
    DIR* dir = ::opendir("/proc/self/fd");
    if (dir == nullptr) {
        return -1;
    }
    while (::readdir(dir) != nullptr) {
        ++count;
    }
    ::closedir(dir);
    return count;
}

GpioLineConfig outputConfig() {
    GpioLineConfig config;
    config.chip = "gpiochip0";
    config.offset = 4;
    config.direction = GpioDirection::kOutput;
    config.active_low = false;
    config.consumer = "powerelec";
    return config;
}

} // namespace

extern "C" int __real_open(const char* path, int flags, ...);
extern "C" int __real_ioctl(int fd, unsigned long request, ...);

extern "C" int __wrap_open(const char* path, int flags, ...) {
    const bool chip = path != nullptr && std::strstr(path, "gpiochip") != nullptr;
    if (!chip) {
        if ((flags & O_CREAT) != 0) {
            va_list args;
            va_start(args, flags);
            const int mode = va_arg(args, int);
            va_end(args);
            return __real_open(path, flags, mode);
        }
        return __real_open(path, flags);
    }

    ++g_mock.open_calls;
    g_mock.path = path;
    if (g_mock.open_errno != 0) {
        errno = g_mock.open_errno;
        return -1;
    }
    (void)flags;
    return __real_open("/dev/null", O_RDONLY | O_CLOEXEC);
}

extern "C" int __wrap_ioctl(int fd, unsigned long request, ...) {
    (void)fd;
    va_list args;
    va_start(args, request);
    void* arg = va_arg(args, void*);
    va_end(args);

    if (request == GPIO_GET_LINEHANDLE_IOCTL) {
        auto* req = static_cast<gpiohandle_request*>(arg);
        g_mock.flags = req->flags;
        g_mock.offset = req->lineoffsets[0];
        g_mock.lines = req->lines;
        g_mock.default_value = req->default_values[0];
        std::memcpy(g_mock.label, req->consumer_label, sizeof(g_mock.label));
        if (g_mock.request_errno != 0) {
            errno = g_mock.request_errno;
            return -1;
        }
        if (g_mock.bad_fd) {
            req->fd = -1;
            return 0;
        }
        int pipes[2] = {-1, -1};
        if (::pipe(pipes) != 0) {
            return -1;
        }
        ::close(pipes[1]);
        req->fd = pipes[0];
        return 0;
    }

    if (request == GPIOHANDLE_SET_LINE_VALUES_IOCTL) {
        auto* data = static_cast<gpiohandle_data*>(arg);
        ++g_mock.set_calls;
        g_mock.last_set = data->values[0];
        if (g_mock.set_fail) {
            errno = EIO;
            return -1;
        }
        g_mock.value = data->values[0];
        if (g_stall_next_set.exchange(false)) {
            {
                std::lock_guard<std::mutex> lock(g_stall_mu);
                g_stalled = true;
            }
            g_stall_cv.notify_all();
            std::unique_lock<std::mutex> lock(g_stall_mu);
            (void)g_stall_cv.wait_for(lock, std::chrono::milliseconds(200), [] { return g_release_stall; });
        }
        return 0;
    }

    if (request == GPIOHANDLE_GET_LINE_VALUES_IOCTL) {
        if (g_mock.get_fail) {
            errno = EIO;
            return -1;
        }
        auto* data = static_cast<gpiohandle_data*>(arg);
        data->values[0] = g_mock.value;
        return 0;
    }

    errno = ENOTTY;
    return -1;
}

// Порядок кейсов повторяет gpio_line.cpp: open/chipPath, close, isOpen, write, read.

TEST_CASE("GpioLine: пустой чип и отрицательное смещение → InvalidConfig", "[gpio]") {
    resetMock();
    GpioLine line;

    GpioLineConfig config;
    config.chip = "";
    config.offset = 1;
    REQUIRE(line.open(config) == GpioResult::kInvalidConfig);
    REQUIRE(!line.isOpen());

    config.chip = "gpiochip0";
    config.offset = -1;
    REQUIRE(line.open(config) == GpioResult::kInvalidConfig);
    REQUIRE(g_mock.open_calls == 0);
    REQUIRE(!line.isOpen());
}

TEST_CASE("GpioLine: имя чипа дополняется /dev, абсолютный путь остаётся", "[gpio]") {
    resetMock();
    g_mock.open_errno = ENOENT;
    GpioLine line;

    GpioLineConfig config = outputConfig();
    config.chip = "gpiochip3";
    REQUIRE(line.open(config) == GpioResult::kOpenFailed);
    REQUIRE(g_mock.path == "/dev/gpiochip3");
    REQUIRE(!line.isOpen());

    config.chip = "/dev/gpiochip3";
    REQUIRE(line.open(config) == GpioResult::kOpenFailed);
    REQUIRE(g_mock.path == "/dev/gpiochip3");
    REQUIRE(g_mock.open_calls == 2);
}

TEST_CASE("GpioLine: занятая линия → Busy, прочий отказ ioctl → RequestFailed", "[gpio]") {
    resetMock();
    g_mock.request_errno = EBUSY;
    GpioLine busy;
    REQUIRE(busy.open(outputConfig()) == GpioResult::kBusy);
    REQUIRE(!busy.isOpen());

    resetMock();
    g_mock.request_errno = EINVAL;
    GpioLine failed;
    REQUIRE(failed.open(outputConfig()) == GpioResult::kRequestFailed);
    REQUIRE(!failed.isOpen());

    resetMock();
    g_mock.bad_fd = true;
    GpioLine bad_fd;
    REQUIRE(bad_fd.open(outputConfig()) == GpioResult::kRequestFailed);
    REQUIRE(!bad_fd.isOpen());
}

TEST_CASE("GpioLine: выход запрашивается с нулём, повторный open не ходит в ядро", "[gpio]") {
    resetMock();
    GpioLine line;
    const GpioLineConfig config = outputConfig();
    REQUIRE(line.open(config) == GpioResult::kOk);
    REQUIRE(line.isOpen());
    REQUIRE(g_mock.flags == GPIOHANDLE_REQUEST_OUTPUT);
    REQUIRE(g_mock.default_value == 0);
    REQUIRE(g_mock.offset == 4);
    REQUIRE(g_mock.lines == 1);
    REQUIRE(std::string(g_mock.label) == "powerelec");

    const int opens = g_mock.open_calls;
    REQUIRE(line.open(config) == GpioResult::kOk);
    REQUIRE(g_mock.open_calls == opens);
}

TEST_CASE("GpioLine: вход и active_low попадают во флаги запроса", "[gpio]") {
    resetMock();
    GpioLine input;
    GpioLineConfig config = outputConfig();
    config.direction = GpioDirection::kInput;
    config.active_low = true;
    config.consumer = "";
    REQUIRE(input.open(config) == GpioResult::kOk);
    REQUIRE(g_mock.flags == (GPIOHANDLE_REQUEST_INPUT | GPIOHANDLE_REQUEST_ACTIVE_LOW));
    REQUIRE(g_mock.label[0] == '\0');

    resetMock();
    GpioLine output;
    config.direction = GpioDirection::kOutput;
    config.active_low = true;
    REQUIRE(output.open(config) == GpioResult::kOk);
    REQUIRE(g_mock.flags == (GPIOHANDLE_REQUEST_OUTPUT | GPIOHANDLE_REQUEST_ACTIVE_LOW));
}

TEST_CASE("GpioLine: длинная метка обрезается до 31 символа", "[gpio]") {
    resetMock();
    GpioLine line;
    GpioLineConfig config = outputConfig();
    config.consumer = std::string(40, 'X');
    REQUIRE(line.open(config) == GpioResult::kOk);
    REQUIRE(std::strlen(g_mock.label) == GPIO_MAX_NAME_SIZE - 1);
    REQUIRE(std::string(g_mock.label) == std::string(GPIO_MAX_NAME_SIZE - 1, 'X'));
}

TEST_CASE("GpioLine: close выхода пишет 0 даже если ioctl записи не прошёл", "[gpio]") {
    resetMock();
    GpioLine line;
    REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
    REQUIRE(line.write(true) == GpioResult::kOk);
    REQUIRE(g_mock.value == 1);

    g_mock.set_calls = 0;
    g_mock.set_fail = true;
    line.close();
    REQUIRE(!line.isOpen());
    REQUIRE(g_mock.set_calls == 1);
    REQUIRE(g_mock.last_set == 0);
    REQUIRE(line.write(true) == GpioResult::kNotOpen);
}

TEST_CASE("GpioLine: close входа линию не гасит", "[gpio]") {
    resetMock();
    GpioLine line;
    GpioLineConfig config = outputConfig();
    config.direction = GpioDirection::kInput;
    REQUIRE(line.open(config) == GpioResult::kOk);

    g_mock.set_calls = 0;
    line.close();
    REQUIRE(!line.isOpen());
    REQUIRE(g_mock.set_calls == 0);

    GpioLine closed;
    closed.close();
    REQUIRE(!closed.isOpen());
}

TEST_CASE("GpioLine: деструктор выхода гасит линию", "[gpio]") {
    resetMock();
    {
        GpioLine line;
        REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
        REQUIRE(line.write(true) == GpioResult::kOk);
        g_mock.set_calls = 0;
    }
    REQUIRE(g_mock.set_calls == 1);
    REQUIRE(g_mock.last_set == 0);
}

TEST_CASE("GpioLine: write до open и при ошибке ioctl", "[gpio]") {
    resetMock();
    GpioLine closed;
    REQUIRE(closed.write(true) == GpioResult::kNotOpen);

    GpioLine line;
    REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
    REQUIRE(line.write(false) == GpioResult::kOk);
    REQUIRE(g_mock.value == 0);
    REQUIRE(line.write(true) == GpioResult::kOk);
    REQUIRE(g_mock.value == 1);

    g_mock.set_fail = true;
    REQUIRE(line.write(false) == GpioResult::kIoFailed);
    REQUIRE(g_mock.value == 1);
}

TEST_CASE("GpioLine: read до open не трогает выход, 0 и не-0 различает", "[gpio]") {
    resetMock();
    GpioLine closed;
    bool value = true;
    REQUIRE(closed.read(value) == GpioResult::kNotOpen);
    REQUIRE(value);

    GpioLine line;
    REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
    g_mock.value = 0;
    value = true;
    REQUIRE(line.read(value) == GpioResult::kOk);
    REQUIRE(!value);

    g_mock.value = 2;
    REQUIRE(line.read(value) == GpioResult::kOk);
    REQUIRE(value);

    g_mock.get_fail = true;
    value = false;
    REQUIRE(line.read(value) == GpioResult::kIoFailed);
    REQUIRE(!value);
}

TEST_CASE("GpioLine: повторный close выход больше не пишет", "[gpio]") {
    resetMock();
    {
        GpioLine line;
        REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
        line.close();
        g_mock.set_calls = 0;
        g_mock.last_set = -1;
        line.close();
        REQUIRE(g_mock.set_calls == 0);
        REQUIRE(g_mock.last_set == -1);
    }
    REQUIRE(g_mock.set_calls == 0);
}

TEST_CASE("GpioLine: неудачный и повторный open не теряют дескрипторы", "[gpio]") {
    resetMock();
    const int before = countFds();
    REQUIRE(before > 0);

    for (int i = 0; i < 20; ++i) {
        GpioLine line;
        REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
        REQUIRE(line.write(true) == GpioResult::kOk);
        line.close();
    }

    resetMock();
    g_mock.request_errno = EBUSY;
    for (int i = 0; i < 20; ++i) {
        GpioLine line;
        REQUIRE(line.open(outputConfig()) == GpioResult::kBusy);
    }

    resetMock();
    g_mock.bad_fd = true;
    for (int i = 0; i < 20; ++i) {
        GpioLine line;
        REQUIRE(line.open(outputConfig()) == GpioResult::kRequestFailed);
    }

    REQUIRE(countFds() == before);
}

TEST_CASE("GpioLine: close во время write оставляет логический 0", "[gpio]") {
    resetMock();
    GpioLine line;
    REQUIRE(line.open(outputConfig()) == GpioResult::kOk);
    g_stall_next_set.store(true);

    std::thread writer([&line] { (void)line.write(true); });

    bool stalled = false;
    {
        std::unique_lock<std::mutex> lock(g_stall_mu);
        stalled = g_stall_cv.wait_for(lock, std::chrono::milliseconds(200), [] { return g_stalled; });
    }
    std::thread closer;
    if (stalled) {
        closer = std::thread([&line] { line.close(); });
    }
    {
        std::lock_guard<std::mutex> lock(g_stall_mu);
        g_release_stall = true;
    }
    g_stall_cv.notify_all();
    writer.join();
    if (closer.joinable()) {
        closer.join();
    }

    REQUIRE(stalled);
    REQUIRE(!line.isOpen());
    REQUIRE(g_mock.last_set == 0);
}
