/*
 * KMDF control device for the Java service.
 *
 * WDF permits at most one control device per driver, so \Device\OpenVSPControl
 * hosts BOTH the management surface (create/remove/enumerate ports) and the
 * port-scoped data path. Every data IOCTL carries an explicit PortId in its
 * input buffer; the driver looks the port up in the shared port list.
 */
#include "openvsp_driver.h"
#include <ntstrsafe.h>

#define OPENVSP_CONTROL_NT_NAME  L"\\Device\\OpenVSPControl"
#define OPENVSP_CONTROL_DOS_NAME L"\\DosDevices\\OpenVSPControl"

EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL OpenVspEvtIoDeviceControl;
EVT_WDF_DEVICE_FILE_CREATE OpenVspEvtControlFileCreate;
EVT_WDF_FILE_CLEANUP OpenVspEvtControlFileCleanup;

static BOOLEAN
OpenVspRequestIsAuthorized(_In_ WDFREQUEST Request, _In_ POPENVSP_DRIVER_CONTEXT Ctx)
{
    WDFFILEOBJECT fileObject = WdfRequestGetFileObject(Request);
    OPENVSP_FILE_CONTEXT* fileCtx;
    BOOLEAN allowed;
    if (fileObject == NULL) return FALSE;
    fileCtx = OpenVspGetFileContext(fileObject);
    WdfSpinLockAcquire(Ctx->PortListLock);
    allowed = (fileCtx->ProcessId != 0 && fileCtx->ProcessId == Ctx->ServiceProcessId);
    WdfSpinLockRelease(Ctx->PortListLock);
    return allowed;
}

POPENVSP_PORT_CONTEXT
OpenVspFindPortById(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _In_ ULONG PortId)
{
    POPENVSP_PORT_CONTEXT found = NULL;
    PLIST_ENTRY entry;

    WdfSpinLockAcquire(Ctx->PortListLock);
    for (entry = Ctx->PortList.Flink; entry != &Ctx->PortList; entry = entry->Flink) {
        POPENVSP_PORT_CONTEXT p = CONTAINING_RECORD(entry, OPENVSP_PORT_CONTEXT, ListEntry);
        if (p->PortId == PortId) { found = p; break; }
    }
    WdfSpinLockRelease(Ctx->PortListLock);
    return found;
}

NTSTATUS
OpenVspCreateControlDevice(_In_ WDFDRIVER Driver, _Out_ WDFDEVICE* ControlDevice)
{
    NTSTATUS status;
    PWDFDEVICE_INIT deviceInit = NULL;
    WDFDEVICE device;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_OBJECT_ATTRIBUTES deviceAttributes, fileAttributes, queueAttributes;
    WDF_FILEOBJECT_CONFIG fileConfig;
    UNICODE_STRING ntName, dosName, sddl;
    OPENVSP_DRIVER_CONTEXT* driverContext = OpenVspGetDriverContext(Driver);

    RtlInitUnicodeString(&sddl, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
    deviceInit = WdfControlDeviceInitAllocate(Driver, &sddl);
    if (deviceInit == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    RtlInitUnicodeString(&ntName, OPENVSP_CONTROL_NT_NAME);
    status = WdfDeviceInitAssignName(deviceInit, &ntName);
    if (!NT_SUCCESS(status)) goto Exit;

    WDF_FILEOBJECT_CONFIG_INIT(&fileConfig, OpenVspEvtControlFileCreate,
                               WDF_NO_EVENT_CALLBACK, OpenVspEvtControlFileCleanup);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&fileAttributes, OPENVSP_FILE_CONTEXT);
    WdfDeviceInitSetFileObjectConfig(deviceInit, &fileConfig, &fileAttributes);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttributes, OPENVSP_DEVICE_CONTEXT);
    /* PDO creation (WdfPdoInitAllocate / WdfPdoInitAssignDeviceID / ...) and the
       data-path queue forwarding are PASSIVE_LEVEL-only. Without this the
       control queue runs at DISPATCH_LEVEL and CREATE_PORT fails with
       STATUS_INVALID_DEVICE_STATE (Win32 error 22). */
    deviceAttributes.ExecutionLevel = WdfExecutionLevelPassive;
    deviceAttributes.SynchronizationScope = WdfSynchronizationScopeDevice;
    status = WdfDeviceCreate(&deviceInit, &deviceAttributes, &device);
    if (!NT_SUCCESS(status)) goto Exit;
    OpenVspGetDeviceContext(device)->Device = device;
    driverContext->ControlDevice = device;

    RtlInitUnicodeString(&dosName, OPENVSP_CONTROL_DOS_NAME);
    status = WdfDeviceCreateSymbolicLink(device, &dosName);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoDeviceControl = OpenVspEvtIoDeviceControl;
    WDF_OBJECT_ATTRIBUTES_INIT(&queueAttributes);
    status = WdfIoQueueCreate(device, &queueConfig, &queueAttributes,
                              &driverContext->ControlQueue);
    if (!NT_SUCCESS(status)) return status;

    WdfControlFinishInitializing(device);
    *ControlDevice = device;
    return STATUS_SUCCESS;
Exit:
    if (deviceInit != NULL) WdfDeviceInitFree(deviceInit);
    return status;
}

VOID
OpenVspEvtControlFileCreate(_In_ WDFDEVICE Device, _In_ WDFREQUEST Request, _In_ WDFFILEOBJECT FileObject)
{
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(WdfDeviceGetDriver(Device));
    OPENVSP_FILE_CONTEXT* fileCtx = OpenVspGetFileContext(FileObject);
    ULONG pid = HandleToULong(PsGetCurrentProcessId());
    NTSTATUS status = STATUS_SUCCESS;

    WdfSpinLockAcquire(ctx->PortListLock);
    if (ctx->ServiceProcessId != 0 && ctx->ServiceProcessId != pid) {
        status = STATUS_ACCESS_DENIED;
    } else {
        ctx->ServiceProcessId = pid;
        ctx->ServiceHandleCount++;
        fileCtx->ProcessId = pid;
    }
    WdfSpinLockRelease(ctx->PortListLock);
    WdfRequestComplete(Request, status);
}

VOID
OpenVspEvtControlFileCleanup(_In_ WDFFILEOBJECT FileObject)
{
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(WdfDeviceGetDriver(WdfFileObjectGetDevice(FileObject)));
    OPENVSP_FILE_CONTEXT* fileCtx = OpenVspGetFileContext(FileObject);
    WdfSpinLockAcquire(ctx->PortListLock);
    if (fileCtx->ProcessId != 0 && fileCtx->ProcessId == ctx->ServiceProcessId) {
        if (ctx->ServiceHandleCount > 0) ctx->ServiceHandleCount--;
        if (ctx->ServiceHandleCount == 0) ctx->ServiceProcessId = 0;
        fileCtx->ProcessId = 0;
    }
    WdfSpinLockRelease(ctx->PortListLock);
}

/*
 * Service read: input = OPENVSP_PORT_SELECT (PortId), output = payload bytes.
 * If the ring is empty and polling is not requested, the request is parked on
 * the port's PendingServiceReadQueue until COM-side data arrives.
 */
static VOID
OpenVspHandleServiceRead(_In_ WDFREQUEST Request, _In_ POPENVSP_DRIVER_CONTEXT Ctx,
                         _In_ BOOLEAN Poll, _In_ size_t InputBufferLength,
                         _In_ size_t OutputBufferLength)
{
    POPENVSP_PORT_CONTEXT port;
    OPENVSP_PORT_SELECT select;
    PVOID input = NULL;
    size_t inputLength = 0;
    PVOID buffer = NULL;
    size_t length = 0;
    NTSTATUS status;
    ULONG transferred = 0;

    if (InputBufferLength < sizeof(select)) {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }
    status = WdfRequestRetrieveInputBuffer(Request, sizeof(select), &input, &inputLength);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }
    RtlCopyMemory(&select, input, sizeof(select));

    port = OpenVspFindPortById(Ctx, select.PortId);
    if (port == NULL) { WdfRequestComplete(Request, STATUS_NOT_FOUND); return; }

    if (OutputBufferLength == 0 || OutputBufferLength > OPENVSP_MAX_TRANSFER) {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(Request, 1, &buffer, &length);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }

    WdfSpinLockAcquire(port->BufferLock);
    transferred = OpenVspRingRead(&port->AppToService, (PUCHAR)buffer,
                                  (ULONG)min(OutputBufferLength, OPENVSP_MAX_TRANSFER));
    WdfSpinLockRelease(port->BufferLock);

    if (transferred != 0) {
        BOOLEAN txEmpty;
        WdfSpinLockAcquire(port->BufferLock);
        txEmpty = (OpenVspRingCount(&port->AppToService) == 0);
        WdfSpinLockRelease(port->BufferLock);
        if (txEmpty && port->ComDevice != NULL)
            OpenVspSignalComEvents(port->ComDevice, SERIAL_EV_TXEMPTY);
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, transferred);
        OpenVspDrainComWrites(port);
        OpenVspDrainServiceReads(port);
        return;
    }

    if (Poll) {
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, 0);
        return;
    }

    status = WdfRequestForwardToIoQueue(Request, port->PendingServiceReadQueue);
    if (NT_SUCCESS(status)) {
        /* Catch a COM write that raced with forwarding this read request. */
        OpenVspDrainServiceReads(port);
        return;
    }
    WdfRequestComplete(Request, status);
}

/*
 * Service write: input = OPENVSP_PORT_WRITE header + inline payload,
 * output = ULONG accepted-byte count.
 */
static VOID
OpenVspHandleServiceWrite(_In_ WDFREQUEST Request, _In_ POPENVSP_DRIVER_CONTEXT Ctx,
                          _In_ size_t InputBufferLength, _In_ size_t OutputBufferLength)
{
    POPENVSP_PORT_CONTEXT port;
    OPENVSP_PORT_WRITE header;
    PVOID input = NULL;
    size_t inputLength = 0;
    PVOID resultBuffer = NULL;
    size_t resultLength = 0;
    const UCHAR* payload;
    NTSTATUS status;
    ULONG transferred = 0;

    if (InputBufferLength < sizeof(header)) {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }
    status = WdfRequestRetrieveInputBuffer(Request, sizeof(header), &input, &inputLength);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }
    RtlCopyMemory(&header, input, sizeof(header));

    if (header.Length == 0 || header.Length > OPENVSP_MAX_TRANSFER ||
        header.Length > inputLength - sizeof(header)) {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }
    if (OutputBufferLength < sizeof(ULONG)) {
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }

    port = OpenVspFindPortById(Ctx, header.PortId);
    if (port == NULL) { WdfRequestComplete(Request, STATUS_NOT_FOUND); return; }

    status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &resultBuffer, &resultLength);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }

    payload = (const UCHAR*)input + sizeof(header);
    WdfSpinLockAcquire(port->BufferLock);
    transferred = OpenVspRingWrite(&port->ServiceToApp, payload, header.Length);
    if (transferred < header.Length && port->ComDevice != NULL) {
        OPENVSP_DEVICE_CONTEXT* comCtx = OpenVspGetDeviceContext(port->ComDevice);
        comCtx->SerialErrors |= SERIAL_ERROR_QUEUEOVERRUN;
    }
    WdfSpinLockRelease(port->BufferLock);

    if (transferred == 0) {
        WdfRequestComplete(Request, STATUS_DEVICE_BUSY);
        return;
    }
    RtlCopyMemory(resultBuffer, &transferred, sizeof(transferred));
    WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(ULONG));
    if (port->ComDevice != NULL) OpenVspSignalComEvents(port->ComDevice, SERIAL_EV_RXCHAR);
    OpenVspDrainComReads(port);
}

static VOID
OpenVspHandleEnumPorts(_In_ WDFREQUEST Request, _In_ POPENVSP_DRIVER_CONTEXT Ctx,
                       _In_ size_t OutputBufferLength)
{
    NTSTATUS status;
    PVOID output = NULL;
    size_t outputLength = 0;
    OPENVSP_ENUM_PORTS_HEADER* header;
    OPENVSP_ENUM_PORT_ENTRY* entries;
    ULONG count = 0;
    size_t capacity;
    PLIST_ENTRY e;

    if (OutputBufferLength < sizeof(OPENVSP_ENUM_PORTS_HEADER)) {
        WdfRequestComplete(Request, STATUS_BUFFER_TOO_SMALL);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(Request, sizeof(OPENVSP_ENUM_PORTS_HEADER),
                                            &output, &outputLength);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }

    header = (OPENVSP_ENUM_PORTS_HEADER*)output;
    entries = (OPENVSP_ENUM_PORT_ENTRY*)(header + 1);
    capacity = (outputLength - sizeof(*header)) / sizeof(*entries);

    WdfSpinLockAcquire(Ctx->PortListLock);
    for (e = Ctx->PortList.Flink; e != &Ctx->PortList; e = e->Flink) count++;
    header->Count = count;
    {
        ULONG i = 0;
        for (e = Ctx->PortList.Flink; e != &Ctx->PortList && i < capacity; e = e->Flink) {
            POPENVSP_PORT_CONTEXT p = CONTAINING_RECORD(e, OPENVSP_PORT_CONTEXT, ListEntry);
            entries[i].PortId = p->PortId;
            entries[i].Flags = (p->ComDevice != NULL) ? 1u : 0u;
            (VOID)RtlStringCchCopyW(entries[i].ComName,
                                    RTL_NUMBER_OF(entries[i].ComName),
                                    p->ComName);
            i++;
        }
        capacity = i;
    }
    WdfSpinLockRelease(Ctx->PortListLock);

    WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS,
                                      sizeof(*header) + capacity * sizeof(*entries));
}

VOID
OpenVspEvtIoDeviceControl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                          _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                          _In_ ULONG IoControlCode)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(WdfDeviceGetDriver(device));
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    PVOID buffer = NULL;
    size_t length = 0;
    PVOID resultBuffer = NULL;
    size_t resultLength = 0;

    if (!OpenVspRequestIsAuthorized(Request, ctx)) {
        WdfRequestComplete(Request, STATUS_ACCESS_DENIED);
        return;
    }

    switch (IoControlCode) {
    case IOCTL_OPENVSP_SERVICE_READ:
        OpenVspHandleServiceRead(Request, ctx, FALSE, InputBufferLength, OutputBufferLength);
        return;
    case IOCTL_OPENVSP_SERVICE_READ_POLL:
        OpenVspHandleServiceRead(Request, ctx, TRUE, InputBufferLength, OutputBufferLength);
        return;
    case IOCTL_OPENVSP_SERVICE_WRITE:
        OpenVspHandleServiceWrite(Request, ctx, InputBufferLength, OutputBufferLength);
        return;

    case IOCTL_OPENVSP_CREATE_PORT: {
        ULONG portId = 0;
        if (OutputBufferLength < sizeof(ULONG)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = OpenVspCreatePort(ctx, &portId);
        if (!NT_SUCCESS(status)) break;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &resultBuffer, &resultLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(resultBuffer, &portId, sizeof(portId));
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(portId));
            return;
        }
        break;
    }
    case IOCTL_OPENVSP_REMOVE_PORT: {
        ULONG portId;
        if (InputBufferLength < sizeof(ULONG)) { status = STATUS_INVALID_BUFFER_SIZE; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &buffer, &length);
        if (!NT_SUCCESS(status)) break;
        RtlCopyMemory(&portId, buffer, sizeof(portId));
        status = OpenVspRemovePort(ctx, portId);
        if (NT_SUCCESS(status)) { WdfRequestComplete(Request, STATUS_SUCCESS); return; }
        break;
    }
    case IOCTL_OPENVSP_ENUM_PORTS:
        OpenVspHandleEnumPorts(Request, ctx, OutputBufferLength);
        return;

    case IOCTL_OPENVSP_GET_PORT_CONFIG: {
        OPENVSP_PORT_CONFIG cfg;
        POPENVSP_PORT_CONTEXT port;
        if (InputBufferLength < sizeof(cfg)) { status = STATUS_INVALID_BUFFER_SIZE; break; }
        if (OutputBufferLength < sizeof(cfg)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(cfg), &buffer, &length);
        if (!NT_SUCCESS(status)) break;
        RtlCopyMemory(&cfg, buffer, sizeof(cfg));
        port = OpenVspFindPortById(ctx, cfg.PortId);
        if (port == NULL) { status = STATUS_NOT_FOUND; break; }
        cfg.Flags = (port->ComDevice != NULL) ? 1u : 0u;
        cfg.BaudRate = port->BaudRate;
        cfg.LineControl = port->LineControl;
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(cfg), &resultBuffer, &resultLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(resultBuffer, &cfg, sizeof(cfg));
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(cfg));
            return;
        }
        break;
    }
    case IOCTL_OPENVSP_SET_PORT_CONFIG: {
        OPENVSP_PORT_CONFIG cfg;
        POPENVSP_PORT_CONTEXT port;
        if (InputBufferLength < sizeof(cfg)) { status = STATUS_INVALID_BUFFER_SIZE; break; }
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(cfg), &buffer, &length);
        if (!NT_SUCCESS(status)) break;
        RtlCopyMemory(&cfg, buffer, sizeof(cfg));
        port = OpenVspFindPortById(ctx, cfg.PortId);
        if (port == NULL) { status = STATUS_NOT_FOUND; break; }

        /* Validate the serial line parameters before persisting them. */
        if (cfg.BaudRate.BaudRate < 1u || cfg.BaudRate.BaudRate > 4000000u ||
            cfg.LineControl.WordLength < 5u || cfg.LineControl.WordLength > 8u ||
            cfg.LineControl.StopBits > 2u || cfg.LineControl.Parity > 4u) {
            status = STATUS_INVALID_PARAMETER;
            break;
        }

        port->BaudRate = cfg.BaudRate;
        port->LineControl = cfg.LineControl;

        /* If the COM function device is already live, apply the new settings
           so a running bridge sees them without a re-enumeration. */
        if (port->ComDevice != NULL) {
            OPENVSP_DEVICE_CONTEXT* comCtx = OpenVspGetDeviceContext(port->ComDevice);
            comCtx->BaudRate = cfg.BaudRate;
            comCtx->LineControl = cfg.LineControl;
        }

        WdfRequestComplete(Request, STATUS_SUCCESS);
        return;
    }

    case IOCTL_OPENVSP_GET_VERSION: {
        ULONG version = OPENVSP_PROTOCOL_VERSION;
        if (OutputBufferLength < sizeof(version)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(version), &buffer, &length);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(buffer, &version, sizeof(version));
            WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(version));
            return;
        }
        break;
    }
    default:
        break;
    }
    WdfRequestComplete(Request, status);
}
