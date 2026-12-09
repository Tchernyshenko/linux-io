// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Powerelec

/**
 * @file gpio_line.hpp
 * @brief Одна линия GPIO через символьное устройство ядра (linehandle v1).
 */

#pragma once

#include "gpio/gpio_result.hpp"
#include "linux_io/unique_fd.hpp"

#include <mutex>
#include <string>
#include <string_view>

namespace linux_io::gpio {

/**
 * @brief Направление линии в запросе к ядру.
 */
enum class GpioDirection {
    kOutput, ///< Выход. close() пишет логический 0 перед тем, как отдать линию.
    kInput, ///< Вход. close() линию не гасит.
};

/**
 * @brief Какую линию открыть и как её подписать в ядре.
 */
struct GpioLineConfig {
    std::string chip{"gpiochip0"}; ///< "gpiochip3" или абсолютный "/dev/gpiochip3".
    int offset{0}; ///< Номер линии внутри чипа. Отрицательный — kInvalidConfig.
    GpioDirection direction{GpioDirection::kOutput}; ///< Выход или вход.
    bool active_low{false}; ///< true — ядро само инвертирует логический уровень.
    std::string consumer{"powerelec"}; ///< Метка потребителя. Ядро хранит 31 символ и ноль.
};

/**
 * @brief Одна открытая линия. Копия запрещена: linehandle у ядра один.
 */
class GpioLine final {
public:
    GpioLine() = default;
    ~GpioLine();

    GpioLine(const GpioLine&) = delete;
    GpioLine& operator=(const GpioLine&) = delete;
    GpioLine(GpioLine&&) = delete;
    GpioLine& operator=(GpioLine&&) = delete;

    /**
     * @brief Запрашивает линию. Пока она открыта, повторный вызов возвращает kOk и новый конфиг не применяет.
     *
     * Выход стартует с логического 0.
     */
    [[nodiscard]] GpioResult open(const GpioLineConfig& config);

    /** @brief Для выхода сначала пишет логический 0, затем отпускает линию. Ошибку записи не поднимает. */
    void close();

    /** @brief true, пока linehandle открыт. */
    [[nodiscard]] bool isOpen() const noexcept;

    /**
     * @brief Пишет логический уровень. На закрытой линии — kNotOpen.
     *
     * Для входа ядро обычно отвергает запись, это kIoFailed.
     */
    [[nodiscard]] GpioResult write(bool value);

    /**
     * @brief Читает логический уровень в @p out_value.
     *
     * До успешного чтения @p out_value не меняется.
     */
    [[nodiscard]] GpioResult read(bool& out_value);

private:
    /** @brief Имя чипа дополняет префиксом "/dev/", абсолютный путь оставляет как есть. */
    [[nodiscard]] static std::string chipPath(std::string_view chip);

    UniqueFd m_fd;
    bool m_output{false}; ///< Линия открыта как выход: close() гасит её перед освобождением.
    mutable std::mutex m_mutex;
};

} // namespace linux_io::gpio
