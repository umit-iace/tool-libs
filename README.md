# Overview

This is a framework including a collection of useful libraries for building
testing rigs developed and used at the UMIT-TIROL Institute of Automation and
Control Engineering. It is designed to be used with
[pyWisp](https://github.com/umit-iace/tool-pywisp), a tool for visualising and
controlling testing rigs.

# Core
This framework is designed to simplify the implementation of a simple experiment
process. The core consists of scheduling capabilities for setting up recurring
and oneshot (Evented) tasks, a batteries-included Experiment structure

## Kernel
The Kernel provides scheduling for regularly recurring tasks. It provides an
interface for the application to register itself, and has only two invariants:
its `tick` method must be called to let it know time passed, and the `idle`
method should be implemented by the platform to not burn through unnecessary
cycles. Two backend implementations are provided: for STM microcontrollers,
actually running the rigs, and for Linux, for simulation purposes.
The Kernel also provides a simple Logger, that can be routed through any Sink
provided by the application, making logging to a file (e.g. simulation), or
through a serial port (on the actual rig) not only possible, but plug-and-play.

## Experiment
The Experiment implements a simple state machine, and provides the entry point
for [pyWisp](https://github.com/umit-iace/tool-pywisp) frame based experiment
control.
On top of the scheduling provided by the Kernel, the Experiment provides
scheduling for tasks during its states, and on the events of state-changes.
Frame ids 1..5 are reserved for the system: 1 experiment control, 2 rig status
(`Experiment::STATUS_ID`), 3 rig log (`Experiment::LOG_ID`), 4..5 for future use.
Application frames must not use them.

The log messages of `k.log` and `e.log` can also be sent to pyWisp, filtered by
level. They keep going to the local sink as well:
```
e.enableLog(out, Logger::bit(Logger::WARN) | Logger::bit(Logger::ERROR));
```
Each message is sent once when it is logged, as frames `[hdr][text]` with at
most 127 B raw text (no prefix, no color). `hdr` bits 0..6 hold the level
(0 print, 1 info, 2 warn, 3 error), bit 7 is set if another part follows.

## Minimal example
A minimal example for this framework can be found
in [tool-pywisp/examples/generic](https://github.com/umit-iace/tool-pywisp/tree/master/examples/generic).

# Utils
Some other utilities are provided by this collection:
 - Buffer - buffer template for storing things
 - Queue - fifo queue template that is used throughout these libraries
 - Deadline - simple solution for keeping track of timeouts
 - Later - a poor man's additions and subtractions upon access instead of upon
 definition
 - AlgDiff - algebraic differentiator, a FIR filter with offline computed
 weights (e.g. from the AlgDiff Python package) estimating a derivative of
 equidistant samples, for scalars and vectors

# Communication
Providing a bunch of helpers for communication with pyWisp, but also for
character streams.
 - Min - main implementation of packing & unpacking data for transfer to / from
 pyWisp
 - FixedFrame - fixed size records (1 byte id + 80 bytes payload) as pyWisp's
 FixedFrameTcpConnection sends them, for reliable byte streams such as TCP
 (pyWisp's TcpConnection uses Min)
 - FrameRegistry - the place where consumers of Frames can sign up for their
 respective IDs
 - SeriesUnpacker - unpack a series of data sent from pyWisp
 - bufferutils.h & line.h - helpers for manipulating character streams

# Control
Helpers for common problems found in control engineering. Currently only
provides a MovingAverage filter and a simple LinearTrajectory generator, but has
aspirations to grow into a more full-fledged toolbox providing implementations
for PID-, and State feedback controllers, Kalman filter, more sofisticated
trajectories, etc.

# Device Drivers
Drivers for the following sensors are implemented:
 - ADS1115 - external analog to digital voltage converter
 - AS5048B - 14-bit rotary position sensor with digital angle
 - AS5145 - hall effect based angular position measurement
 - BMI160 - 6axis Inertial Measurement Unit
 - BNO085 - 9axis Position/Motion sensor with integrated sensor fusion engine
 - HMC5883L - multi-chip three-axis magnetic sensor
 - MAX31855 - temperature measurement using thermocouples
 - MAX31865 - temperature measurement using temperature dependent resistors like
 the PT100
 - QMC5883L - multi-chip three-axis magnetic sensor
 - SSD1315 - 128x64 monochrome OLED (SSD1306 command set), see HMI
Additionally supported devices include:
 - ODrive - main implementation of communication between ODrive High performance
 motor control to / from  microcontroller

# HMI
Small local user interface for configuring a rig without a PC: `dev/SSD1315.h`
(128x64 I2C OLED), and in `ui/` a framebuffer with a 5x7 font (`gfx.h`), a
push-button rotary encoder (`input.h`) and a declarative menu (`menu.h`).
`ui/` is hardware independent and tested on the host (`tests/hmi.cpp`).

```cpp
#include <dev/SSD1315.h>
#include <ui/menu.h>
#include <sys/encoder.h>

I2C::HW i2c{{.i2c = I2C2, .sda = {GPIO_PIN_11, GPIOB, GPIO_AF4_I2C2, GPIO_PULLUP,
        GPIO_SPEED_FREQ_VERY_HIGH, GPIO_MODE_AF_OD}, .scl = {...}, .baud = 400000}};
SSD1315 oled{i2c};
TIMER::Encoder enc{{.tim = TIM3,
    .a = {GPIO_PIN_6, GPIOC, GPIO_AF2_TIM3, GPIO_PULLUP},
    .b = {GPIO_PIN_7, GPIOC, GPIO_AF2_TIM3, GPIO_PULLUP}, .filter = 0xf}};
DIO btn{GPIO_PIN_8, GPIOC, GPIO_MODE_INPUT, GPIO_PULLUP};
UI::Knob knob;  // 4 counts per detent (ACZ11 20 ppr / 20 detents)

int32_t setpoint = 100; float kp = 1.5; uint8_t mode; bool pump;
const char *const modes[] = {"Aus", "Manuell", "Regelung"};
float height() { return sensor.get(); }
void drawWifi(UI::Canvas &c) { c.text(0, 14, "SSID labor"); c.text(0, 24, "10.0.0.2"); }

const UI::Item params[] = {
    UI::Int("Sollwert", setpoint, 0, 300, 5, "mm"),
    UI::Float("Kp", kp, 0, 10, 0.1, 1, "", [] { ctrl.setKp(kp); }),
    UI::Bool("Pumpe", pump),
};
const UI::Item root[] = {
    UI::Enum("Modus", mode, modes),
    UI::Value("Höhe", height, 1, "mm"),
    UI::Sub("Parameter", params),
    UI::Action("Nullen", [] { enc.zero(); }),
    UI::Page("WLAN", drawWifi),
};
UI::Menu menu{"Ball-in-Tube", root};

void hmi(uint32_t now, uint32_t) {
    bool detent = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) && HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_7);
    knob.update(enc, !btn.get(), now, detent);
    menu.input(knob, now);
    static auto shown = UI::Menu::AWAKE;
    if (menu.power() != shown) {
        shown = menu.power();
        oled.contrast(shown == UI::Menu::DIM ? 0x08 : 0x7f);
        oled.on(shown != UI::Menu::SLEEP);
    }
    menu.render(oled);  // the display is the canvas
    oled.flush(now);    // sends only changed pages, non-blocking
}

int main() {
    menu.icons = [] { return uint8_t(wifiUp | (e.state == Experiment::RUN) << 2); }; // Icon::ALL bits
    k.every(20, hmi);
    k.run();
}
```

# STM
An implementation for the Kernel backend that makes integration with
microcontrollers a breeze.
The Hardware Abstraction Layers from STMicroelectronics are unified and wrapped
in (hopefully) easier to use classes.
Currently only the F4 and F7 families of microcontrollers are supported. The
following classes are implemented:
 - gpio.h - DIO & AFIO classes encapsulating digital pins
 - ADC::HW - ADC interface support
 - I2C::HW - I2C interface support
 - TIMER::HW - support for the timer peripherals
 - TIMER::PWM - support for outputting Pulse Width Modulated signals on a pin
 - TIMER::Encoder - quadrature encoder support
 - UART::HW - UART interface
 - SPI::HW - SPI interface support

# Linux
An implementation for the Kernel backend for simulation purposes.
The following communication backends are implemented in sys/comm.h:
 - TTY - serial ports and other character devices
 - UDP - datagram server, answers whoever sent data last (use with Min)
 - TCP - stream server, one client at a time (use with FixedFrame)

# Usage
This package provides two CMake library targets:
 - `tool-libs` - providing the framework and utilities
 - `tool-libs-stm` - providing microcontroller support
 - `tool-libs-linux` - providing linux backend

For no-fuss usage include the following lines in your `CMakeLists.txt`:
``` cmake
    include(FetchContent)
    FetchContent_Declare(tool-libs
            GIT_REPOSITORY https://github.com/umit-iace/tool-libs
            GIT_TAG TOOLLIBVERSION
            )
    FetchContent_MakeAvailable(tool-libs)
    target_link_libraries(YOURTARGETNAME tool-libs)
```

Make sure to set `TOOLLIBVERSION` and `YOURTARGETNAME`

On STM32 with [stm32-cmake](https://github.com/ObKo/stm32-cmake) one call links
`tool-libs-stm`, the peripheral targets and the CMSIS/HAL modules they need
(parts: `uart spi i2c can adc pwm encoder timer gpio`):
``` cmake
    find_package(CMSIS COMPONENTS STM32F7 REQUIRED)
    find_package(HAL COMPONENTS STM32F7 REQUIRED)
    tool_libs_stm_link(YOURTARGETNAME STM32F767ZI uart spi adc)
```

# Documentation
Documentation is provided inline with the implementation, but can also be built
into user-friendly html files. Make sure you have `doxygen` and `dot` (from the
graphviz package) installed, then run
``` shell
doxygen docs/doxyfile && xdg-open html/index.html
```
alternatively building the documentation is also available from a cmake target
so you can build the documentation right alongside your project. The target is
named `tool-libs-docs`. An online version can be found [here](https://umit-iace.github.io/tool-libs/).

# Contributing

Every bit of help is appreciated! Whether it's just raising issues, fixing
typos, or going as far as to provide support for different controllers or
sensors. The source can be found on
[GitHub](https://github.com/umit-iace/tool-libs).

Thank you for helping out!
