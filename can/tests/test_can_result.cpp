// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "can/can_frame.hpp"
#include "can/can_result.hpp"
#include "unit_test/harness.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

using namespace linux_io::can;

namespace {

constexpr CanResult kAllResults[] = {
    CanResult::kOk,
    CanResult::kInvalidConfig,
    CanResult::kNotOpen,
    CanResult::kTimeout,
    CanResult::kOpenFailed,
    CanResult::kBindFailed,
    CanResult::kSendFailed,
    CanResult::kRecvFailed,
};

constexpr std::string_view kAllTexts[] = {
    "ok",
    "invalid config",
    "not open",
    "timeout",
    "open failed",
    "bind failed",
    "send failed",
    "recv failed",
};

constexpr std::size_t kAllResultsCount = sizeof(kAllResults) / sizeof(kAllResults[0]);

} // namespace

TEST_CASE("CanResult: toString совпадает с текстом и уникален", "[can]") {
    static_assert(sizeof(kAllTexts) / sizeof(kAllTexts[0]) == kAllResultsCount);
    for (std::size_t i = 0; i < kAllResultsCount; ++i) {
        const std::string_view text = toString(kAllResults[i]);
        REQUIRE(text == kAllTexts[i]);
        REQUIRE(text != "unknown can result");
        for (std::size_t j = i + 1; j < kAllResultsCount; ++j) {
            REQUIRE(text != toString(kAllResults[j]));
        }
    }
    REQUIRE(toString(static_cast<CanResult>(255)) == "unknown can result");
}

TEST_CASE("CanFrame: поля по умолчанию нулевые", "[can]") {
    const CanFrame frame;
    REQUIRE(frame.id == 0);
    REQUIRE(frame.dlc == 0);
    REQUIRE(!frame.extended);
    REQUIRE(!frame.rtr);
    for (const std::uint8_t byte : frame.data) {
        REQUIRE(byte == 0);
    }
}
