// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

#pragma once

#include "uart/uart_transport.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <vector>

namespace linux_io::uart::test {

class FakeUartTransport final : public UartTransport {
public:
    UartResult connect() override {
        ++m_connect_calls;
        if (m_fail_connect) {
            m_open = false;
            return UartResult::kOpenFailed;
        }
        m_open = true;
        return UartResult::kOk;
    }

    void disconnect() override {
        ++m_disconnect_calls;
        m_open = false;
        m_rx.clear();
    }

    [[nodiscard]] bool isOpen() const noexcept override {
        return m_open;
    }

    UartResult send(const uint8_t* data, size_t size) override {
        ++m_send_calls;
        if (!m_open) {
            return UartResult::kNotOpen;
        }
        if (m_fail_send) {
            return UartResult::kSendFailed;
        }
        m_last_request.assign(data, data + size);
        return UartResult::kOk;
    }

    UartResult receive(uint8_t* out_data, size_t max_size, size_t& actual_size, int /*timeout_ms*/) override {
        ++m_receive_calls;
        actual_size = 0;
        if (!m_open) {
            return UartResult::kNotOpen;
        }
        if (m_fail_receive) {
            return m_fail_receive_result;
        }
        if (m_rx.empty()) {
            return UartResult::kTimeout;
        }
        const size_t n = std::min(max_size, m_rx.size());
        for (size_t i = 0; i < n; ++i) {
            out_data[i] = m_rx.front();
            m_rx.pop_front();
        }
        actual_size = n;
        return UartResult::kOk;
    }

    UartResult receiveExact(uint8_t* out_data, size_t size, int timeout_ms) override {
        size_t got = 0;
        while (got < size) {
            size_t chunk = 0;
            const auto result = receive(out_data + got, size - got, chunk, timeout_ms);
            if (result != UartResult::kOk) {
                return result;
            }
            got += chunk;
        }
        return UartResult::kOk;
    }

    void flush() override {
        ++m_flush_calls;
        m_rx.clear();
    }

    void queueResponse(const std::vector<uint8_t>& bytes) {
        m_rx.insert(m_rx.end(), bytes.begin(), bytes.end());
    }

    void setFailConnect(bool value) {
        m_fail_connect = value;
    }

    void setFailSend(bool value) {
        m_fail_send = value;
    }

    void setFailReceive(bool value, UartResult result = UartResult::kTimeout) {
        m_fail_receive = value;
        m_fail_receive_result = result;
    }

    [[nodiscard]] const std::vector<uint8_t>& lastRequest() const {
        return m_last_request;
    }

    [[nodiscard]] int sendCalls() const {
        return m_send_calls;
    }

private:
    bool m_open{false};
    bool m_fail_connect{false};
    bool m_fail_send{false};
    bool m_fail_receive{false};
    UartResult m_fail_receive_result{UartResult::kTimeout};

    std::deque<uint8_t> m_rx;
    std::vector<uint8_t> m_last_request;

    int m_connect_calls{0};
    int m_send_calls{0};
    int m_disconnect_calls{0};
    int m_receive_calls{0};
    int m_flush_calls{0};
};

} // namespace linux_io::uart::test
