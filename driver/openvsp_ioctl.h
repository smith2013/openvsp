#pragma once
/* Kernel-mode build: CTL_CODE and device type constants are provided by
 * <ntddk.h>/<wdm.h>. Do not include user-mode <winioctl.h> here. */

/* ------------------------------------------------------------------ */
/* Data-path IOCTLs. Handled by each per-port data device.            */
/* ------------------------------------------------------------------ */
#define IOCTL_OPENVSP_SERVICE_READ  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_DATA)
#define IOCTL_OPENVSP_SERVICE_WRITE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_WRITE_DATA) /* ULONG accepted-byte count in output */
#define IOCTL_OPENVSP_GET_VERSION   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_DATA)
#define IOCTL_OPENVSP_SERVICE_READ_POLL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_READ_DATA)

/* ------------------------------------------------------------------ */
/* Management IOCTLs. Handled by the control device.                  */
/* ------------------------------------------------------------------ */
#define IOCTL_OPENVSP_CREATE_PORT    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x810, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA)
#define IOCTL_OPENVSP_REMOVE_PORT    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x811, METHOD_BUFFERED, FILE_WRITE_DATA)
#define IOCTL_OPENVSP_ENUM_PORTS     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x812, METHOD_BUFFERED, FILE_READ_DATA)
#define IOCTL_OPENVSP_GET_PORT_CONFIG CTL_CODE(FILE_DEVICE_UNKNOWN, 0x813, METHOD_BUFFERED, FILE_READ_DATA)
#define IOCTL_OPENVSP_SET_PORT_CONFIG CTL_CODE(FILE_DEVICE_UNKNOWN, 0x814, METHOD_BUFFERED, FILE_WRITE_DATA)

#define OPENVSP_MAX_TRANSFER 65536u
#define OPENVSP_PROTOCOL_VERSION 2u
#define OPENVSP_MAX_PORTS 256u

/*
 * Port-scoped data-path request headers. WDF permits only one control device
 * per driver, so every data IOCTL is handled by \Device\OpenVSPControl and
 * carries an explicit PortId.
 */
typedef struct _OPENVSP_PORT_SELECT {
    ULONG PortId;
} OPENVSP_PORT_SELECT, *POPENVSP_PORT_SELECT;

typedef struct _OPENVSP_PORT_WRITE {
    ULONG PortId;
    ULONG Length; /* inline payload length; the payload follows immediately */
} OPENVSP_PORT_WRITE, *POPENVSP_PORT_WRITE;

/*
 * Port configuration (protocol v2). The Java service owns the serial/TCP
 * settings; the driver persists the serial line parameters so it can configure
 * the virtual COM device and report them back via GET_PORT_CONFIG. Layout
 * (16 bytes, 4-byte aligned): PortId@0, Flags@4, BaudRate@8, StopBits@12,
 * Parity@13, WordLength@14, pad@15.
 */
typedef struct _OPENVSP_PORT_CONFIG {
    ULONG PortId;
    ULONG Flags; /* bit 0 (value 1) = COM device bound and present (derived, read-only) */
    SERIAL_BAUD_RATE BaudRate;
    SERIAL_LINE_CONTROL LineControl;
} OPENVSP_PORT_CONFIG, *POPENVSP_PORT_CONFIG;

/*
 * IOCTL_OPENVSP_ENUM_PORTS returns an OPENVSP_ENUM_PORTS_HEADER immediately
 * followed by Count OPENVSP_ENUM_PORT_ENTRY records. The driver truncates the
 * record list to fit the caller's output buffer; Count always reflects the
 * real number of ports.
 */
typedef struct _OPENVSP_ENUM_PORTS_HEADER {
    ULONG Count;
} OPENVSP_ENUM_PORTS_HEADER, *POPENVSP_ENUM_PORTS_HEADER;

typedef struct _OPENVSP_ENUM_PORT_ENTRY {
    ULONG PortId;
    ULONG Flags;     /* bit 0 (value 1) = COM device bound and present */
    WCHAR ComName[16]; /* e.g. L"COM10"; empty while the COM identity is unresolved */
} OPENVSP_ENUM_PORT_ENTRY, *POPENVSP_ENUM_PORT_ENTRY;
