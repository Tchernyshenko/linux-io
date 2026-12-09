// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "uart/uart_result.hpp"
#include "unit_test/harness.hpp"

#include <cstddef>
#include <string_view>

using namespace linux_io::uart;

namespace {

constexpr UartResult kAllResults[] = {
    UartResult::kOk,
    UartResult::kInvalidConfig,
    UartResult::kNotOpen,
    UartResult::kTimeout,
    UartResult::kOpenFailed,
    UartResult::kConfigureFailed,
    UartResult::kSendFailed,
    UartResult::kRecvFailed,
};

constexpr std::string_view kAllTexts[] = {
    "ok",
    "invalid config",
    "not open",
    "timeout",
    "open failed",
    "configure failed",
    "send failed",
    "recv failed",
};

constexpr std::size_t kAllResultsCount = sizeof(kAllResults) / sizeof(kAllResults[0]);

} // namespace

TEST_CASE("UartResult: toString совпадает с текстом и уникален", "[uart_result]") {
    static_assert(sizeof(kAllTexts) / sizeof(kAllTexts[0]) == kAllResultsCount);
    for (std::size_t i = 0; i < kAllResultsCount; ++i) {
        const std::string_view text = toString(kAllResults[i]);
        REQUIRE(text == kAllTexts[i]);
        REQUIRE(text != "unknown uart result");
        for (std::size_t j = i + 1; j < kAllResultsCount; ++j) {
            REQUIRE(text != toString(kAllResults[j]));
        }
    }
}
