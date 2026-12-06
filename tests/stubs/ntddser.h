#pragma once
#include <stdint.h>
typedef struct _SERIAL_TIMEOUTS { uint32_t ReadIntervalTimeout, ReadTotalTimeoutMultiplier, ReadTotalTimeoutConstant, WriteTotalTimeoutMultiplier, WriteTotalTimeoutConstant; } SERIAL_TIMEOUTS;
typedef struct _SERIAL_BAUD_RATE { uint32_t BaudRate; } SERIAL_BAUD_RATE;
typedef struct _SERIAL_LINE_CONTROL { uint8_t StopBits, Parity, WordLength; } SERIAL_LINE_CONTROL;
#define STOP_BIT_1 0
#define STOP_BITS_1_5 1
#define STOP_BITS_2 2
#define NO_PARITY 0
#define ODD_PARITY 1
#define EVEN_PARITY 2
#define MARK_PARITY 3
#define SPACE_PARITY 4
#define SERIAL_DTR_STATE 1
#define SERIAL_RTS_STATE 2
#define SERIAL_EV_RXCHAR 0x0001
#define SERIAL_EV_TXEMPTY 0x0004
