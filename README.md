# linux-io

C++17 userspace drivers for a Linux board: UART, SocketCAN, GPIO linehandle, and IIO ADC. Each one is a static library. The tree has no GB/T, Modbus, or MQTT.

Драйверы платы на C++17. Четыре статические библиотеки, без прикладного протокола. Исключений нет: каждый вызов возвращает свой `enum` и `toString()`. Общий RAII-дескриптор — `linux_io::UniqueFd` в `linux_io/unique_fd.hpp`.

| Драйвер | Цель | Библиотека | Заголовок |
|---|---|---|---|
| UART | `uart::uart` | `libuart.a` | `uart/uart_driver.hpp` |
| SocketCAN | `can::can` | `libboard_can.a` | `can/can_driver.hpp` |
| GPIO | `gpio::gpio` | `libboard_gpio.a` | `gpio/gpio_line.hpp` |
| IIO ADC | `iio_adc::iio_adc` | `libiio_adc.a` | `iio_adc/iio_adc_driver.hpp` |

`can::can` и `gpio::gpio` — псевдонимы. Файлы называются `board_can` и `board_gpio`, чтобы не столкнуться с чужими целями `can` и `gpio`.

Каталог выключается флагом `LINUX_IO_BUILD_UART`, `LINUX_IO_BUILD_CAN`, `LINUX_IO_BUILD_GPIO` или `LINUX_IO_BUILD_IIO_ADC`. По умолчанию все четыре включены.

```
cmake -S . -B build \
  -DLINUX_IO_BUILD_TESTING=ON \
  -DUART_BUILD_TESTING=ON -DCAN_BUILD_TESTING=ON \
  -DGPIO_BUILD_TESTING=ON -DIIO_ADC_BUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

`LINUX_IO_BUILD_TESTING` собирает тесты `UniqueFd`. Флаг `*_BUILD_TESTING` собирает тесты своего драйвера и заодно общий harness. Железо для тестов не нужно.

## UART

POSIX TTY в raw 8N1. Кадра протокола нет: `send`, `receive` и `receiveExact` переносят байты. Своего потока приёма нет. Скорости: 9600, 19200, 38400, 57600, 115200, 230400.

Пространство `linux_io::uart`. Заголовок `uart/uart_driver.hpp`.

```cpp
#include "uart/uart_driver.hpp"

#include <cstdint>

linux_io::uart::UartDriver port{linux_io::uart::UartConfig{"/dev/ttyS3", 115200}};
if (port.connect() != linux_io::uart::UartResult::kOk) {
    return 1;
}
const std::uint8_t byte = 0x55;
if (port.send(&byte, 1) != linux_io::uart::UartResult::kOk) {
    return 1;
}
```

Тест открывает PTY и гоняет `uart_tests`. Флаг сборки тестов: `UART_BUILD_TESTING`.

## SocketCAN

Классический CAN на одном интерфейсе, не больше 8 байт данных. Сокет неблокирующий: полная очередь передачи — это `kTimeout`, не обрыв. Своего потока приёма нет.

Пространство `linux_io::can`. Заголовок `can/can_driver.hpp`, кадр — `can/can_frame.hpp`.

```cpp
#include "can/can_driver.hpp"

linux_io::can::CanDriver can{linux_io::can::CanConfig{"can0"}};
if (can.connect() != linux_io::can::CanResult::kOk) {
    return 1;
}

linux_io::can::CanFrame frame;
frame.id = 0x123;
frame.dlc = 2;
frame.data[0] = 0x10;
frame.data[1] = 0x01;
if (can.send(frame) != linux_io::can::CanResult::kOk) {
    return 1;
}
```

`dlc` больше 8 `send()` отвергает. Идентификатор обрезается до 11 бит, для `extended == true` — до 29.

Тест подменяет `socket`, `bind`, `ioctl`, `poll`, `read` и `write`. Цель: `can_tests`. Флаг: `CAN_BUILD_TESTING`.

## GPIO

Одна линия через linehandle v1 символьного устройства. Имя чипа — `gpiochip3` или абсолютный `/dev/gpiochip3`. Выход открывается логическим 0, `close()` перед отпусканием снова пишет 0. Вход `close()` не гасит.

Пространство `linux_io::gpio`. Заголовок `gpio/gpio_line.hpp`.

```cpp
#include "gpio/gpio_line.hpp"

linux_io::gpio::GpioLineConfig config{"gpiochip0", 12, linux_io::gpio::GpioDirection::kOutput};
linux_io::gpio::GpioLine line;
if (line.open(config) != linux_io::gpio::GpioResult::kOk) {
    return 1;
}
if (line.write(true) != linux_io::gpio::GpioResult::kOk) {
    return 1;
}
```

Занятую линию ядро отдаёт как `kBusy`. Запись во вход — `kIoFailed`.

Тест подменяет `open` и `ioctl`. Цель: `gpio_tests`. Флаг: `GPIO_BUILD_TESTING`.

## IIO ADC

Чтение `in_voltageN_raw` через sysfs. Каталог по умолчанию — `/sys/bus/iio/devices/iio:device0`; путь `/dev/iio:deviceN` переводится туда же. Каналов не больше 8. `readVolts` умножает сырой код на масштаб из `in_voltage_scale`.

Пространство `linux_io::iio_adc`. Заголовок `iio_adc/iio_adc_driver.hpp`.

```cpp
#include "iio_adc/iio_adc_driver.hpp"

linux_io::iio_adc::IioAdcDriver adc{
    linux_io::iio_adc::IioAdcConfig{"/sys/bus/iio/devices/iio:device0"}};
if (adc.open() != linux_io::iio_adc::IioAdcResult::kOk) {
    return 1;
}
double volts = 0.0;
if (adc.readVolts(0, volts) != linux_io::iio_adc::IioAdcResult::kOk) {
    return 1;
}
```

До успешного чтения `volts` не меняется. Масштаб Rockchip в милливольтах на LSB драйвер переводит в вольты на LSB.

Тест собирает временный sysfs. Цель: `iio_adc_tests`. Флаг: `IIO_ADC_BUILD_TESTING`.
