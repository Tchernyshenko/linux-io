# linux-io

C++17 userspace drivers for a Linux board: UART, SocketCAN, GPIO linehandle, and IIO ADC. Each one is a static library. The tree has no GB/T, Modbus, or MQTT.

Драйверы платы на C++17. Четыре статические цели, без протокола GB/T, Modbus и MQTT.

## Example

Send one classic CAN frame on `can0`:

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
return can.send(frame) == linux_io::can::CanResult::kOk ? 0 : 1;
```

UART follows the same shape: `linux_io::uart::UartDriver` takes `UartConfig{"/dev/ttyS3", 115200}`, then `connect()` and `send()`.

| Цель | Пространство | Заголовок |
|---|---|---|
| `uart::uart` | `linux_io::uart` | `uart/uart_driver.hpp` |
| `can::can` | `linux_io::can` | `can/can_driver.hpp` |
| `gpio::gpio` | `linux_io::gpio` | `gpio/gpio_line.hpp` |
| `iio_adc::iio_adc` | `linux_io::iio_adc` | `iio_adc/iio_adc_driver.hpp` |

`linux_io::UniqueFd` — один заголовок `linux_io/unique_fd.hpp`.

Каталог выключается флагом `LINUX_IO_BUILD_UART`, `LINUX_IO_BUILD_CAN`, `LINUX_IO_BUILD_GPIO` или `LINUX_IO_BUILD_IIO_ADC`.

```
cmake -S . -B build \
  -DUART_BUILD_TESTING=ON -DCAN_BUILD_TESTING=ON \
  -DGPIO_BUILD_TESTING=ON -DIIO_ADC_BUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

UART проверяется на PTY, CAN — подменой `socket`/`poll`/`read`/`write`, GPIO — подменой `open`/`ioctl`, ADC — временным sysfs. Железо для тестов не нужно.
