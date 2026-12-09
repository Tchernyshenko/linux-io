// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#include "fake_uart_transport.hpp"
#include "unit_test/harness.hpp"

#include <array>

using namespace linux_io::uart;
using linux_io::uart::test::FakeUartTransport;

// Подделка интерфейса UartTransport. Порядок — методы интерфейса.

TEST_CASE("FakeUart: connect / fail / disconnect / isOpen", "[uart]") {
    FakeUartTransport transport;
    REQUIRE(!transport.isOpen());

    transport.setFailConnect(true);
    REQUIRE(transport.connect() == UartResult::kOpenFailed);
    REQUIRE(!transport.isOpen());

    transport.setFailConnect(false);
    REQUIRE(transport.connect() == UartResult::kOk);
    REQUIRE(transport.isOpen());

    transport.queueResponse({0x01});
    transport.disconnect();
    REQUIRE(!transport.isOpen());

    REQUIRE(transport.connect() == UartResult::kOk);
    std::array<uint8_t, 1> out{};
    size_t actual = 5;
    REQUIRE(transport.receive(out.data(), out.size(), actual, 10) == UartResult::kTimeout);
    REQUIRE(actual == 0);
}

TEST_CASE("FakeUart: send требует открытый порт и пишет байты", "[uart]") {
    FakeUartTransport transport;
    const uint8_t payload[] = {0x01, 0x02};
    REQUIRE(transport.send(payload, sizeof(payload)) == UartResult::kNotOpen);

    REQUIRE(transport.connect() == UartResult::kOk);
    transport.setFailSend(true);
    REQUIRE(transport.send(payload, sizeof(payload)) == UartResult::kSendFailed);
    REQUIRE(transport.sendCalls() == 2);

    transport.setFailSend(false);
    REQUIRE(transport.send(payload, sizeof(payload)) == UartResult::kOk);
    REQUIRE(transport.lastRequest().size() == 2);
    REQUIRE(transport.lastRequest()[0] == 0x01);
    REQUIRE(transport.lastRequest()[1] == 0x02);
}

TEST_CASE("FakeUart: receive на закрытом порте и при отказе", "[uart]") {
    FakeUartTransport transport;
    std::array<uint8_t, 2> out{};
    size_t actual = 4;
    REQUIRE(transport.receive(out.data(), out.size(), actual, 10) == UartResult::kNotOpen);
    REQUIRE(actual == 0);

    REQUIRE(transport.connect() == UartResult::kOk);
    transport.setFailReceive(true, UartResult::kRecvFailed);
    actual = 4;
    REQUIRE(transport.receive(out.data(), out.size(), actual, 10) == UartResult::kRecvFailed);
    REQUIRE(actual == 0);
}

TEST_CASE("FakeUart: receiveExact собирает очередь и останавливается на ошибке", "[uart]") {
    FakeUartTransport transport;
    REQUIRE(transport.connect() == UartResult::kOk);
    transport.queueResponse({0x10, 0x20, 0x30, 0x40});

    std::array<uint8_t, 4> out{};
    REQUIRE(transport.receiveExact(out.data(), out.size(), 50) == UartResult::kOk);
    REQUIRE(out[0] == 0x10);
    REQUIRE(out[3] == 0x40);

    transport.setFailReceive(true, UartResult::kRecvFailed);
    REQUIRE(transport.receiveExact(out.data(), out.size(), 50) == UartResult::kRecvFailed);
}

TEST_CASE("FakeUart: flush очищает очередь", "[uart]") {
    FakeUartTransport transport;
    REQUIRE(transport.connect() == UartResult::kOk);
    transport.queueResponse({0x01, 0x02});
    transport.flush();

    std::array<uint8_t, 2> out{};
    size_t actual = 3;
    REQUIRE(transport.receive(out.data(), out.size(), actual, 10) == UartResult::kTimeout);
    REQUIRE(actual == 0);
}
