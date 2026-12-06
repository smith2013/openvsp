/* Shared context + port context lifecycle for the KMDF driver. */
#include "openvsp_driver.h"

static NTSTATUS
OpenVspRingAllocate(_Out_ OPENVSP_RING* Ring, _In_ ULONG Capacity)
{
    PUCHAR memory = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, Capacity, OPENVSP_POOL_TAG);
    if (memory == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(memory, Capacity);
    OpenVspRingInitialize(Ring, memory, Capacity);
    return STATUS_SUCCESS;
}

static VOID
OpenVspRingFree(_Inout_ OPENVSP_RING* Ring)
{
    if (Ring->Buffer != NULL) {
        ExFreePoolWithTag(Ring->Buffer, OPENVSP_POOL_TAG);
        RtlZeroMemory(Ring, sizeof(*Ring));
    }
}

NTSTATUS
OpenVspInitializeSharedContext(_In_ WDFDRIVER Driver)
{
    NTSTATUS status;
    WDF_OBJECT_ATTRIBUTES attributes;
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(Driver);
    RtlZeroMemory(ctx, sizeof(*ctx));
    ctx->Driver = Driver;
    InitializeListHead(&ctx->PortList);
    ctx->NextPortId = 1;
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    status = WdfSpinLockCreate(&attributes, &ctx->PortListLock);
    if (!NT_SUCCESS(status)) return status;
    return STATUS_SUCCESS;
}

NTSTATUS
OpenVspAllocatePortContext(_In_ WDFDEVICE Pdo, _In_ ULONG PortId, _Out_ POPENVSP_PORT_CONTEXT* Port)
{
    NTSTATUS status;
    WDF_OBJECT_ATTRIBUTES attributes;
    POPENVSP_PORT_CONTEXT port;

    *Port = NULL;
    port = (POPENVSP_PORT_CONTEXT)ExAllocatePool2(POOL_FLAG_NON_PAGED,
                                                  sizeof(OPENVSP_PORT_CONTEXT),
                                                  OPENVSP_POOL_TAG);
    if (port == NULL) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(port, sizeof(*port));
    port->Pdo = Pdo;
    port->PortId = PortId;
    port->BaudRate.BaudRate = 9600;
    port->LineControl.StopBits = STOP_BIT_1;
    port->LineControl.Parity = NO_PARITY;
    port->LineControl.WordLength = 8;

    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    status = WdfSpinLockCreate(&attributes, &port->BufferLock);
    if (!NT_SUCCESS(status)) goto Error;

    status = OpenVspRingAllocate(&port->AppToService, OPENVSP_RING_CAPACITY);
    if (!NT_SUCCESS(status)) goto Error;
    status = OpenVspRingAllocate(&port->ServiceToApp, OPENVSP_RING_CAPACITY);
    if (!NT_SUCCESS(status)) goto Error;

    *Port = port;
    return STATUS_SUCCESS;

Error:
    OpenVspDestroyPortContext(port);
    return status;
}

NTSTATUS
OpenVspFinalizePortContext(_In_ POPENVSP_PORT_CONTEXT Port, _In_ WDFDEVICE ComDevice)
{
    NTSTATUS status;
    WDF_IO_QUEUE_CONFIG queueConfig;

    Port->ComDevice = ComDevice;
    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchManual);
    status = WdfIoQueueCreate(ComDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES,
                              &Port->PendingServiceReadQueue);
    return status;
}

VOID
OpenVspDestroyPortContext(_In_ POPENVSP_PORT_CONTEXT Port)
{
    if (Port == NULL) return;
    OpenVspRingFree(&Port->ServiceToApp);
    OpenVspRingFree(&Port->AppToService);
    if (Port->BufferLock != NULL) {
        WdfObjectDelete(Port->BufferLock);
        Port->BufferLock = NULL;
    }
    if (Port->PdoName != NULL) {
        ExFreePoolWithTag(Port->PdoName, OPENVSP_POOL_TAG);
        Port->PdoName = NULL;
    }
    ExFreePoolWithTag(Port, OPENVSP_POOL_TAG);
}

VOID
OpenVspFreeSharedContext(_In_ WDFDRIVER Driver)
{
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(Driver);
    /* Port contexts are normally destroyed by OpenVspEvtComDeviceCleanup (or by
       OpenVspRemovePort when the function driver never bound). Defensively
       reclaim any that remain at driver unload. */
    while (!IsListEmpty(&ctx->PortList)) {
        PLIST_ENTRY entry = RemoveHeadList(&ctx->PortList);
        POPENVSP_PORT_CONTEXT port = CONTAINING_RECORD(entry, OPENVSP_PORT_CONTEXT, ListEntry);
        OpenVspDestroyPortContext(port);
    }
    if (ctx->PortListLock != NULL) {
        WdfObjectDelete(ctx->PortListLock);
        ctx->PortListLock = NULL;
    }
    ctx->DefaultPort = NULL;
    ctx->BusDevice = NULL;
}
