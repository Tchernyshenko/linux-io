// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file can_frame.hpp
 * @brief Классический кадр CAN, не больше 8 байт данных.
 */

#pragma once

#include <array>
#include <cstdint>

namespace linux_io::can {

/**
 * @brief Кадр, который видит вызывающий.
 *
 * Флаги ядра сюда не кладутся: расширенный идентификатор — это extended, запрос — rtr.
 */
struct CanFrame {
    std::uint32_t id{0};  ///< 11 бит, если extended == false, иначе 29.
    bool extended{false}; ///< true — расширенный кадр (EFF).
    bool rtr{false};      ///< true — remote transmission request.
    std::uint8_t dlc{0};  ///< Число байт данных, 0..8. Больше 8 send() отвергает.
    std::array<std::uint8_t, 8> data{}; ///< Поле данных. Значимы первые dlc байт.
};

} // namespace linux_io::can
