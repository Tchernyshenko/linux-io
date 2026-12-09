// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "iio_adc/iio_adc_result.hpp"
#include "unit_test/harness.hpp"

#include <cstddef>
#include <string_view>

using namespace linux_io::iio_adc;

namespace {

constexpr IioAdcResult kAllResults[] = {
    IioAdcResult::kOk,
    IioAdcResult::kInvalidConfig,
    IioAdcResult::kNotOpen,
    IioAdcResult::kOpenFailed,
    IioAdcResult::kReadFailed,
};

constexpr std::string_view kAllTexts[] = {
    "ok",
    "invalid config",
    "not open",
    "open failed",
    "read failed",
};

constexpr std::size_t kAllResultsCount = sizeof(kAllResults) / sizeof(kAllResults[0]);

} // namespace

TEST_CASE("IioAdcResult: toString совпадает с текстом и уникален", "[iio_adc]") {
    static_assert(sizeof(kAllTexts) / sizeof(kAllTexts[0]) == kAllResultsCount);
    for (std::size_t i = 0; i < kAllResultsCount; ++i) {
        const std::string_view text = toString(kAllResults[i]);
        REQUIRE(text == kAllTexts[i]);
        REQUIRE(text != "unknown iio_adc result");
        for (std::size_t j = i + 1; j < kAllResultsCount; ++j) {
            REQUIRE(text != toString(kAllResults[j]));
        }
    }
}
