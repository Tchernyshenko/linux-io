// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "iio_adc/iio_adc_driver.hpp"
#include "unit_test/harness.hpp"

#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <locale>
#include <stdlib.h>
#include <string>

using namespace linux_io::iio_adc;

namespace {

struct Sysfs {
    std::string root;

    Sysfs() {
        char tmpl[] = "/tmp/iio-adc-XXXXXX";
        if (::mkdtemp(tmpl) != nullptr) {
            root = tmpl;
        }
    }

    ~Sysfs() {
        if (!root.empty()) {
            std::filesystem::remove_all(root);
        }
    }

    Sysfs(const Sysfs&) = delete;
    Sysfs& operator=(const Sysfs&) = delete;

    void put(const std::string& name, const std::string& bytes) const {
        std::ofstream out(root + "/" + name, std::ios::trunc);
        out << bytes;
    }

    void erase(const std::string& name) const {
        std::filesystem::remove(root + "/" + name);
    }
};

constexpr double kDefaultScale = 1.8 / 1023.0;

int g_pread_eintr_left = 0; ///< Сколько pread подряд вернут EINTR, затем обычное чтение.
int g_count_opens = 0; ///< 1 — считать open() канала.
int g_open_calls = 0;

/** @brief Десятичная запятая, чтобы поймать чтение масштаба не в классической локали. */
struct CommaDecimal : std::numpunct<char> {
protected:
    char do_decimal_point() const override {
        return ',';
    }
};

struct LocaleRestore {
    std::locale saved;
    ~LocaleRestore() {
        std::locale::global(saved);
    }
};

} // namespace

extern "C" ssize_t __real_pread(int fd, void* buf, size_t count, off_t offset);
extern "C" int __real_open(const char* path, int flags, ...);

extern "C" ssize_t __wrap_pread(int fd, void* buf, size_t count, off_t offset) {
    if (g_pread_eintr_left > 0) {
        --g_pread_eintr_left;
        errno = EINTR;
        return -1;
    }
    return __real_pread(fd, buf, count, offset);
}

extern "C" int __wrap_open(const char* path, int flags, ...) {
    if (g_count_opens != 0) {
        ++g_open_calls;
    }
    if ((flags & O_CREAT) != 0) {
        va_list args;
        va_start(args, flags);
        const mode_t mode = static_cast<mode_t>(va_arg(args, int));
        va_end(args);
        return __real_open(path, flags, mode);
    }
    return __real_open(path, flags);
}

// Порядок кейсов повторяет iio_adc_driver.cpp:
// normalizeScale, open/resolveSysfsPath, close/isOpen, readRaw, readVolts, accessors.

TEST_CASE("IioAdcDriver: масштаб мВ/LSB делится на 1000, В/LSB остаётся", "[iio_adc]") {
    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(0.0) == kDefaultScale);
    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(-1.0) == kDefaultScale);

    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(1.8) == 1.8 / 1000.0);
    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(1.8074958129) == 1.8074958129 / 1000.0);
    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(0.1) == 0.1 / 1000.0);

    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(0.0017578125) == 0.0017578125);
    REQUIRE(IioAdcDriver::normalizeScaleToVoltsPerLsb(0.099) == 0.099);
}

TEST_CASE("IioAdcDriver: пустой путь → InvalidConfig, состояние не публикуется", "[iio_adc]") {
    IioAdcDriver driver(IioAdcConfig{""});
    REQUIRE(driver.open() == IioAdcResult::kInvalidConfig);
    REQUIRE(!driver.isOpen());
    REQUIRE(driver.name().empty());
    REQUIRE(driver.sysfsPath().empty());
    REQUIRE(driver.scale() == kDefaultScale);
}

TEST_CASE("IioAdcDriver: нет каталога sysfs → OpenFailed", "[iio_adc]") {
    IioAdcDriver driver(IioAdcConfig{"/tmp/iio-adc-missing-everest"});
    REQUIRE(driver.open() == IioAdcResult::kOpenFailed);
    REQUIRE(!driver.isOpen());
    REQUIRE(driver.sysfsPath().empty());
}

TEST_CASE("IioAdcDriver: /dev/iio:deviceN ищется в sysfs и без узла не открывается", "[iio_adc]") {
    IioAdcDriver driver(IioAdcConfig{"/dev/iio:device99"});
    REQUIRE(driver.open() == IioAdcResult::kOpenFailed);
    REQUIRE(!driver.isOpen());
    REQUIRE(driver.name().empty());
    REQUIRE(driver.sysfsPath().empty());
}

TEST_CASE("IioAdcDriver: open читает имя, обрезает перевод строки и берёт масштаб по умолчанию", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\r\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);
    REQUIRE(driver.isOpen());
    REQUIRE(driver.name() == "saradc");
    REQUIRE(driver.sysfsPath() == sysfs.root);
    REQUIRE(driver.scale() == kDefaultScale);
}

TEST_CASE("IioAdcDriver: масштаб из файла нормализуется, мусор оставляет умолчание", "[iio_adc]") {
    Sysfs millivolts;
    REQUIRE(!millivolts.root.empty());
    millivolts.put("name", "saradc\n");
    millivolts.put("in_voltage_scale", "1.8\n");
    IioAdcDriver mv(IioAdcConfig{millivolts.root});
    REQUIRE(mv.open() == IioAdcResult::kOk);
    REQUIRE(mv.scale() == 1.8 / 1000.0);

    Sysfs volts;
    REQUIRE(!volts.root.empty());
    volts.put("name", "saradc\n");
    volts.put("in_voltage_scale", "0.0017578125\n");
    IioAdcDriver v(IioAdcConfig{volts.root});
    REQUIRE(v.open() == IioAdcResult::kOk);
    REQUIRE(v.scale() == 0.0017578125);

    Sysfs garbage;
    REQUIRE(!garbage.root.empty());
    garbage.put("name", "saradc\n");
    garbage.put("in_voltage_scale", "abc\n");
    IioAdcDriver bad(IioAdcConfig{garbage.root});
    REQUIRE(bad.open() == IioAdcResult::kOk);
    REQUIRE(bad.scale() == kDefaultScale);

    Sysfs zero;
    REQUIRE(!zero.root.empty());
    zero.put("name", "saradc\n");
    zero.put("in_voltage_scale", "0\n");
    IioAdcDriver none(IioAdcConfig{zero.root});
    REQUIRE(none.open() == IioAdcResult::kOk);
    REQUIRE(none.scale() == kDefaultScale);
}

TEST_CASE("IioAdcDriver: масштаб с точкой читается при локали с запятой", "[iio_adc]") {
    const std::locale comma(std::locale::classic(), new CommaDecimal);
    LocaleRestore restore{std::locale::global(comma)};

    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage_scale", "1.8\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);
    REQUIRE(driver.scale() == 1.8 / 1000.0);
}

TEST_CASE("IioAdcDriver: повторный open не перечитывает имя и масштаб", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage_scale", "1.8\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);

    sysfs.put("name", "other\n");
    sysfs.put("in_voltage_scale", "0.002\n");
    REQUIRE(driver.open() == IioAdcResult::kOk);
    REQUIRE(driver.name() == "saradc");
    REQUIRE(driver.scale() == 1.8 / 1000.0);
}

TEST_CASE("IioAdcDriver: неудачный open после close не возвращает старое имя", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage_scale", "1.8\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);
    driver.close();
    REQUIRE(!driver.isOpen());
    REQUIRE(driver.name().empty());
    REQUIRE(driver.sysfsPath().empty());
    // close() не сбрасывает последний масштаб.
    REQUIRE(driver.scale() == 1.8 / 1000.0);

    sysfs.erase("name");
    REQUIRE(driver.open() == IioAdcResult::kOpenFailed);
    REQUIRE(!driver.isOpen());
    REQUIRE(driver.name().empty());
    REQUIRE(driver.scale() == 1.8 / 1000.0);
}

TEST_CASE("IioAdcDriver: readRaw до open и вне диапазона каналов", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    IioAdcDriver driver(IioAdcConfig{sysfs.root});

    std::uint16_t raw = 99;
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kNotOpen);
    REQUIRE(raw == 99);

    REQUIRE(driver.open() == IioAdcResult::kOk);
    raw = 99;
    REQUIRE(driver.readRaw(IioAdcDriver::kMaxChannels, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
}

TEST_CASE("IioAdcDriver: readRaw читает границы и повторно использует дескриптор", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage0_raw", "0\n");
    sysfs.put("in_voltage3_raw", "  100\n");
    sysfs.put("in_voltage7_raw", "65535\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);

    std::uint16_t raw = 1;
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 0);
    REQUIRE(driver.readRaw(3, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 100);
    REQUIRE(driver.readRaw(7, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 65535);

    sysfs.erase("in_voltage0_raw");
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 0);
}

TEST_CASE("IioAdcDriver: readRaw отвергает нечисло, отрицательное и значение больше 65535", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage0_raw", "\n");
    sysfs.put("in_voltage1_raw", "-3\n");
    sysfs.put("in_voltage2_raw", "65536\n");
    sysfs.put("in_voltage3_raw", "nope\n");
    sysfs.put("in_voltage4_raw", "12abc\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);

    std::uint16_t raw = 99;
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
    REQUIRE(driver.readRaw(1, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
    REQUIRE(driver.readRaw(2, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
    REQUIRE(driver.readRaw(3, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
    REQUIRE(driver.readRaw(4, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
    // Хвост "12abc" — отказ разбора, дескриптор канала не закрывается.
    sysfs.erase("in_voltage4_raw");
    sysfs.put("in_voltage4_raw", "15\n");
    REQUIRE(driver.readRaw(4, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
}

TEST_CASE("IioAdcDriver: пустое чтение закрывает дескриптор, разбор мусора — нет", "[iio_adc]") {
    Sysfs empty_then_new;
    REQUIRE(!empty_then_new.root.empty());
    empty_then_new.put("name", "saradc\n");
    empty_then_new.put("in_voltage0_raw", "");

    IioAdcDriver reopened(IioAdcConfig{empty_then_new.root});
    REQUIRE(reopened.open() == IioAdcResult::kOk);
    std::uint16_t raw = 99;
    REQUIRE(reopened.readRaw(0, raw) == IioAdcResult::kReadFailed);

    empty_then_new.erase("in_voltage0_raw");
    empty_then_new.put("in_voltage0_raw", "15\n");
    REQUIRE(reopened.readRaw(0, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 15);

    Sysfs kept;
    REQUIRE(!kept.root.empty());
    kept.put("name", "saradc\n");
    kept.put("in_voltage0_raw", "nope\n");

    IioAdcDriver sticky(IioAdcConfig{kept.root});
    REQUIRE(sticky.open() == IioAdcResult::kOk);
    raw = 99;
    REQUIRE(sticky.readRaw(0, raw) == IioAdcResult::kReadFailed);
    kept.erase("in_voltage0_raw");
    kept.put("in_voltage0_raw", "15\n");
    raw = 99;
    REQUIRE(sticky.readRaw(0, raw) == IioAdcResult::kReadFailed);
    REQUIRE(raw == 99);
}

TEST_CASE("IioAdcDriver: один EINTR не ломает замер и не закрывает канал", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage0_raw", "42\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);

    g_open_calls = 0;
    g_count_opens = 1;
    g_pread_eintr_left = 1;
    std::uint16_t raw = 0;
    const IioAdcResult result = driver.readRaw(0, raw);
    g_count_opens = 0;

    REQUIRE(result == IioAdcResult::kOk);
    REQUIRE(raw == 42);
    REQUIRE(g_pread_eintr_left == 0);
    REQUIRE(g_open_calls == 1);
}

TEST_CASE("IioAdcDriver: close закрывает каналы, следующий open читает заново", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage0_raw", "5\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    REQUIRE(driver.open() == IioAdcResult::kOk);
    std::uint16_t raw = 0;
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 5);

    sysfs.erase("in_voltage0_raw");
    driver.close();
    sysfs.put("name", "other\n");
    sysfs.put("in_voltage0_raw", "9\n");
    REQUIRE(driver.open() == IioAdcResult::kOk);
    REQUIRE(driver.name() == "other");
    REQUIRE(driver.readRaw(0, raw) == IioAdcResult::kOk);
    REQUIRE(raw == 9);
}

TEST_CASE("IioAdcDriver: readVolts до open не трогает выход и умножает сырое на масштаб", "[iio_adc]") {
    Sysfs sysfs;
    REQUIRE(!sysfs.root.empty());
    sysfs.put("name", "saradc\n");
    sysfs.put("in_voltage_scale", "1.8\n");
    sysfs.put("in_voltage0_raw", "1000\n");

    IioAdcDriver driver(IioAdcConfig{sysfs.root});
    double volts = -1.0;
    REQUIRE(driver.readVolts(0, volts) == IioAdcResult::kNotOpen);
    REQUIRE(volts == -1.0);

    REQUIRE(driver.open() == IioAdcResult::kOk);
    REQUIRE(driver.readVolts(0, volts) == IioAdcResult::kOk);
    REQUIRE(volts == 1000.0 * (1.8 / 1000.0));

    volts = -1.0;
    REQUIRE(driver.readVolts(3, volts) == IioAdcResult::kReadFailed);
    REQUIRE(volts == -1.0);
}

TEST_CASE("IioAdcDriver: до open имя и путь пустые, масштаб — умолчание", "[iio_adc]") {
    const IioAdcDriver driver(IioAdcConfig{"/tmp/not-opened"});
    REQUIRE(driver.name().empty());
    REQUIRE(driver.sysfsPath().empty());
    REQUIRE(driver.scale() == kDefaultScale);
    REQUIRE(!driver.isOpen());
}
