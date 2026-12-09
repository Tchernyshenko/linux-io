// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "gpio/gpio_result.hpp"
#include "unit_test/harness.hpp"

#include <cstddef>
#include <string_view>

using namespace linux_io::gpio;

namespace {

constexpr GpioResult kAllResults[] = {
    GpioResult::kOk,
    GpioResult::kInvalidConfig,
    GpioResult::kNotOpen,
    GpioResult::kOpenFailed,
    GpioResult::kRequestFailed,
    GpioResult::kBusy,
    GpioResult::kIoFailed,
};

constexpr std::string_view kAllTexts[] = {
    "ok",
    "invalid config",
    "not open",
    "open failed",
    "request failed",
    "busy",
    "io failed",
};

constexpr std::size_t kAllResultsCount = sizeof(kAllResults) / sizeof(kAllResults[0]);

} // namespace

TEST_CASE("GpioResult: toString совпадает с текстом и уникален", "[gpio]") {
    static_assert(sizeof(kAllTexts) / sizeof(kAllTexts[0]) == kAllResultsCount);
    for (std::size_t i = 0; i < kAllResultsCount; ++i) {
        const std::string_view text = toString(kAllResults[i]);
        REQUIRE(text == kAllTexts[i]);
        REQUIRE(text != "unknown gpio result");
        for (std::size_t j = i + 1; j < kAllResultsCount; ++j) {
            REQUIRE(text != toString(kAllResults[j]));
        }
    }
}
