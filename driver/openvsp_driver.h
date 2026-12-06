#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <ntddser.h>
#include "openvsp_ioctl.h"

#define OPENVSP_POOL_TAG 'pSVO'
#define OPENVSP_RING_CAPACITY (256u * 1024u)

typedef struct _OPENVSP_RING {
    PUCHAR Buffer;
    ULONG Capacity;
    ULONG Head;
    ULONG Tail;
    ULONG Count;
} OPENVSP_RING, *POPENVSP_RING;

typedef struct _OPENVSP_PORT_CONTEXT OPENVSP_PORT_CONTEXT, *POPENVSP_PORT_CONTEXT;

typedef struct _OPENVSP_DEVICE_CONTEXT {
    WDFDEVICE Device;
    WDFQUEUE PendingComReadQueue;
    WDFQUEUE PendingComWriteQueue;
    WDFQUEUE WaitMaskQueue;
    WDFQUEUE DefaultQueue;
    WDFMEMORY PdoNameMemory;
    PWCHAR PdoName;
    BOOLEAN CreatedLegacyHardwareKey;
    SERIAL_TIMEOUTS Timeouts;
    SERIAL_BAUD_RATE BaudRate;
    SERIAL_LINE_CONTROL LineControl;
    SERIAL_CHARS Chars;
    SERIAL_HANDFLOW Handflow;
    ULONG WaitMask;
    ULONG PendingEvents;
    volatile LONG WaitRequestPending;
    ULONG ModemControl;
    ULONG SerialErrors; /* accumulated SERIAL_ERROR_* flags, cleared by GET_COMMSTATUS */
    POPENVSP_PORT_CONTEXT Port; /* per-port data path (rings, lock, service read queue) */
} OPENVSP_DEVICE_CONTEXT, *POPENVSP_DEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENVSP_DEVICE_CONTEXT, OpenVspGetDeviceContext)


typedef struct _OPENVSP_READ_REQUEST_CONTEXT {
    WDFQUEUE Queue;
    WDFTIMER Timer;
    size_t RequestedLength;
    size_t BytesRead;
    ULONGLONG StartTime100ns;
    ULONGLONG LastByteTime100ns;
    ULONGLONG TotalTimeout100ns;
    ULONGLONG IntervalTimeout100ns;
    BOOLEAN ImmediateReturn;
} OPENVSP_READ_REQUEST_CONTEXT, *POPENVSP_READ_REQUEST_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENVSP_READ_REQUEST_CONTEXT, OpenVspGetReadRequestContext)

typedef struct _OPENVSP_WRITE_REQUEST_CONTEXT {
    WDFQUEUE Queue;
    WDFTIMER Timer;
    size_t RequestedLength;
    ULONGLONG StartTime100ns;
    ULONGLONG TotalTimeout100ns;
} OPENVSP_WRITE_REQUEST_CONTEXT, *POPENVSP_WRITE_REQUEST_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENVSP_WRITE_REQUEST_CONTEXT, OpenVspGetWriteRequestContext)

/*
 * Per-port data path + PnP object linkage.
 */
typedef struct _OPENVSP_PORT_CONTEXT {
    LIST_ENTRY ListEntry;
    ULONG PortId;
    WDFDEVICE Pdo;          /* raw child PDO created by the bus role */
    WDFDEVICE ComDevice;    /* function device (COM) once the function driver binds */
    WDFQUEUE PendingServiceReadQueue;
    WDFSPINLOCK BufferLock;
    OPENVSP_RING AppToService;
    OPENVSP_RING ServiceToApp;
    PWCHAR PdoName;         /* physical device object name for bus->function correlation */
    SERIAL_BAUD_RATE BaudRate;      /* persisted serial line settings (protocol v2) */
    SERIAL_LINE_CONTROL LineControl;
    WCHAR ComName[16];              /* resolved COM identity, e.g. L"COM10" */
} OPENVSP_PORT_CONTEXT, *POPENVSP_PORT_CONTEXT;

typedef struct _OPENVSP_DRIVER_CONTEXT {
    WDFDRIVER Driver;
    WDFDEVICE ControlDevice;
    WDFDEVICE BusDevice;    /* Root\OPENVSPBUS FDO, parent of dynamic PDOs */
    WDFQUEUE ControlQueue;
    WDFSPINLOCK PortListLock;
    LIST_ENTRY PortList;
    ULONG NextPortId;
    ULONG ServiceProcessId;
    ULONG ServiceHandleCount;
    /* Back-compat shim: first-created port, used only while a control-device
       data path still exists. Removed once data IOCTLs are port-scoped. */
    POPENVSP_PORT_CONTEXT DefaultPort;
} OPENVSP_DRIVER_CONTEXT, *POPENVSP_DRIVER_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENVSP_DRIVER_CONTEXT, OpenVspGetDriverContext)

typedef struct _OPENVSP_FILE_CONTEXT {
    ULONG ProcessId;
} OPENVSP_FILE_CONTEXT, *POPENVSP_FILE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(OPENVSP_FILE_CONTEXT, OpenVspGetFileContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD OpenVspEvtDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP OpenVspEvtDriverContextCleanup;
EVT_WDF_OBJECT_CONTEXT_CLEANUP OpenVspEvtComDeviceCleanup;
EVT_WDF_OBJECT_CONTEXT_CLEANUP OpenVspEvtBusDeviceCleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL OpenVspEvtComIoDeviceControl;
EVT_WDF_IO_QUEUE_IO_CANCELED_ON_QUEUE OpenVspEvtWaitMaskCanceled;
EVT_WDF_IO_QUEUE_IO_CANCELED_ON_QUEUE OpenVspEvtComReadCanceled;
EVT_WDF_IO_QUEUE_IO_CANCELED_ON_QUEUE OpenVspEvtComWriteCanceled;
EVT_WDF_TIMER OpenVspEvtReadTimeout;
EVT_WDF_TIMER OpenVspEvtWriteTimeout;

NTSTATUS OpenVspCreateControlDevice(_In_ WDFDRIVER Driver, _Out_ WDFDEVICE* ControlDevice);
NTSTATUS OpenVspInitializeSharedContext(_In_ WDFDRIVER Driver);
VOID OpenVspFreeSharedContext(_In_ WDFDRIVER Driver);

/* Port context lifecycle (driverentry_integration.c). */
NTSTATUS OpenVspAllocatePortContext(_In_ WDFDEVICE Pdo, _In_ ULONG PortId, _Out_ POPENVSP_PORT_CONTEXT* Port);
NTSTATUS OpenVspFinalizePortContext(_In_ POPENVSP_PORT_CONTEXT Port, _In_ WDFDEVICE ComDevice);
VOID OpenVspDestroyPortContext(_In_ POPENVSP_PORT_CONTEXT Port);

/* Port lookup shared between the control device and the bus role. */
POPENVSP_PORT_CONTEXT OpenVspFindPortById(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _In_ ULONG PortId);

/* Bus role (openvsp_bus.c). */
NTSTATUS OpenVspEvtBusDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit);
NTSTATUS OpenVspCreatePort(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _Out_ ULONG* PortId);
NTSTATUS OpenVspRemovePort(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _In_ ULONG PortId);

NTSTATUS OpenVspConfigureComDevice(_In_ WDFDEVICE Device);
NTSTATUS OpenVspConfigureComIdentity(_In_ WDFDEVICE Device);
VOID OpenVspRingInitialize(_Out_ OPENVSP_RING* Ring, _In_reads_bytes_(Capacity) PUCHAR Buffer, _In_ ULONG Capacity);
ULONG OpenVspRingRead(_Inout_ OPENVSP_RING* Ring, _Out_writes_bytes_(Length) PUCHAR Destination, _In_ ULONG Length);
ULONG OpenVspRingWrite(_Inout_ OPENVSP_RING* Ring, _In_reads_bytes_(Length) const UCHAR* Source, _In_ ULONG Length);
ULONG OpenVspRingCount(_In_ const OPENVSP_RING* Ring);
VOID OpenVspDrainServiceReads(_In_ POPENVSP_PORT_CONTEXT Port);
VOID OpenVspDrainComReads(_In_ POPENVSP_PORT_CONTEXT Port);
VOID OpenVspDrainComWrites(_In_ POPENVSP_PORT_CONTEXT Port);
VOID OpenVspSignalComEvents(_In_ WDFDEVICE Device, _In_ ULONG Events);
VOID OpenVspEvtComIoRead(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length);
VOID OpenVspEvtComIoWrite(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length);
