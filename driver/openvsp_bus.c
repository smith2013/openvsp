/* Bus-driver role: Root\OPENVSPBUS FDO + dynamic Root\OPENVSPPORT child PDOs. */
#include "openvsp_driver.h"
#include <ntstrsafe.h>

#define OPENVSP_BUS_DEVICE_ID  L"Root\\OPENVSPBUS"
#define OPENVSP_PORT_DEVICE_ID L"Root\\OPENVSPPORT"
#define OPENVSP_PORT_COMPATIBLE_PREFIX L"Root\\OPENVSPPORT\\"

/*
 * Identification description for a dynamically enumerated child port. The
 * WDFCHILDLIST machinery copies this into its internal list (default copy is
 * RtlCopyMemory) and hands it back to OpenVspEvtChildListCreateDevice when the
 * child PDO must be instantiated. PortId is the only per-child data we need;
 * the port context (rings, queues, lock) is allocated ahead of time and looked
 * up by this id.
 */
typedef struct _OPENVSP_CHILD_IDENTIFICATION_DESCRIPTION {
    WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER Header;
    ULONG PortId;
} OPENVSP_CHILD_IDENTIFICATION_DESCRIPTION, *POPENVSP_CHILD_IDENTIFICATION_DESCRIPTION;

EVT_WDF_CHILD_LIST_CREATE_DEVICE OpenVspEvtChildListCreateDevice;

VOID
OpenVspEvtBusDeviceCleanup(_In_ WDFOBJECT Object)
{
    WDFDEVICE device = (WDFDEVICE)Object;
    OPENVSP_DRIVER_CONTEXT* ctx = OpenVspGetDriverContext(WdfDeviceGetDriver(device));
    if (ctx->BusDevice == device) ctx->BusDevice = NULL;
}

NTSTATUS
OpenVspEvtBusDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_CHILD_LIST_CONFIG childListConfig;
    WDFDEVICE busDevice;
    OPENVSP_DRIVER_CONTEXT* ctx = OpenVspGetDriverContext(Driver);

    /*
     * Register the framework-managed dynamic child list BEFORE WdfDeviceCreate.
     * PDOs must be created in EvtChildListCreateDevice (never by calling
     * WdfPdoInitAllocate from an arbitrary IOCTL handler); otherwise
     * WdfDeviceCreate fails with STATUS_INVALID_DEVICE_STATE.
     */
    WDF_CHILD_LIST_CONFIG_INIT(&childListConfig,
                               sizeof(OPENVSP_CHILD_IDENTIFICATION_DESCRIPTION),
                               OpenVspEvtChildListCreateDevice);
    WdfFdoInitSetDefaultChildListConfig(DeviceInit, &childListConfig, WDF_NO_OBJECT_ATTRIBUTES);

    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.EvtCleanupCallback = OpenVspEvtBusDeviceCleanup;
    status = WdfDeviceCreate(&DeviceInit, &attributes, &busDevice);
    if (!NT_SUCCESS(status)) return status;
    ctx->BusDevice = busDevice;
    return STATUS_SUCCESS;
}

/*
 * Framework callback: turn a child identification description into a real PDO.
 * ChildInit is a valid PDO init created by the framework, so we only assign
 * the device id, instance id and call WdfDeviceCreate (no WdfPdoInitAllocate).
 * This runs at PASSIVE_LEVEL.
 */
NTSTATUS
OpenVspEvtChildListCreateDevice(
    _In_ WDFCHILDLIST ChildList,
    _In_ PWDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER IdentificationDescription,
    _In_ PWDFDEVICE_INIT ChildInit)
{
    POPENVSP_CHILD_IDENTIFICATION_DESCRIPTION desc =
        (POPENVSP_CHILD_IDENTIFICATION_DESCRIPTION)IdentificationDescription;
    WDFDEVICE busDevice = WdfChildListGetDevice(ChildList);
    POPENVSP_DRIVER_CONTEXT ctx = OpenVspGetDriverContext(WdfDeviceGetDriver(busDevice));
    POPENVSP_PORT_CONTEXT port;
    UNICODE_STRING deviceIdStr, hardwareIdStr, compatibleIdStr, instanceIdStr;
    WCHAR instanceId[16];
    WCHAR compatibleId[48];
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFDEVICE pdo;
    NTSTATUS status;

    port = OpenVspFindPortById(ctx, desc->PortId);
    if (port == NULL) return STATUS_NOT_FOUND;

    /*
     * AssignDeviceID supplies the device instance path segment. PnP still needs
     * a HardwareID to match the INF's [Manufacturer] entry (Root\OPENVSPPORT).
     * Without WdfPdoInitAddHardwareID the child is created with an empty
     * HardwareID and is reported as CM_PROB_NOT_CONFIGURED ("No drivers found").
     */
    RtlInitUnicodeString(&deviceIdStr, OPENVSP_PORT_DEVICE_ID);
    status = WdfPdoInitAssignDeviceID(ChildInit, &deviceIdStr);
    if (!NT_SUCCESS(status)) return status;

    RtlInitUnicodeString(&hardwareIdStr, OPENVSP_PORT_DEVICE_ID);
    status = WdfPdoInitAddHardwareID(ChildInit, &hardwareIdStr);
    if (!NT_SUCCESS(status)) return status;

    /*
     * Append a per-port compatible id ("Root\OPENVSPPORT\<id>"). The function
     * driver reads this from the PDO's DevicePropertyCompatibleIDs in
     * OpenVspEvtPortDeviceAdd to resolve the port id. This is a robust
     * correlation key that survives PnP re-enumeration (no raw DEVICE_OBJECT or
     * physical-device-object-name lifetime assumptions).
     */
    status = RtlStringCchPrintfW(compatibleId, RTL_NUMBER_OF(compatibleId),
                                 L"%s%u", OPENVSP_PORT_COMPATIBLE_PREFIX, desc->PortId);
    if (!NT_SUCCESS(status)) return status;
    RtlInitUnicodeString(&compatibleIdStr, compatibleId);
    status = WdfPdoInitAddCompatibleID(ChildInit, &compatibleIdStr);
    if (!NT_SUCCESS(status)) return status;

    status = RtlStringCchPrintfW(instanceId, RTL_NUMBER_OF(instanceId), L"%u", desc->PortId);
    if (!NT_SUCCESS(status)) return status;
    RtlInitUnicodeString(&instanceIdStr, instanceId);
    status = WdfPdoInitAssignInstanceID(ChildInit, &instanceIdStr);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    status = WdfDeviceCreate(&ChildInit, &attributes, &pdo);
    if (!NT_SUCCESS(status)) return status;

    port->Pdo = pdo;

    return STATUS_SUCCESS;
}

NTSTATUS
OpenVspCreatePort(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _Out_ ULONG* PortIdOut)
{
    NTSTATUS status;
    ULONG id;
    WDFCHILDLIST childList;
    POPENVSP_PORT_CONTEXT port = NULL;
    OPENVSP_CHILD_IDENTIFICATION_DESCRIPTION desc;

    *PortIdOut = 0;
    if (Ctx->BusDevice == NULL) return STATUS_DEVICE_NOT_READY;

    WdfSpinLockAcquire(Ctx->PortListLock);
    if (Ctx->NextPortId == 0 || Ctx->NextPortId > OPENVSP_MAX_PORTS) {
        WdfSpinLockRelease(Ctx->PortListLock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    id = Ctx->NextPortId++;
    WdfSpinLockRelease(Ctx->PortListLock);

    /* Allocate the shared port context up front; the PDO is attached to it by
       OpenVspEvtChildListCreateDevice once the framework enumerates the child. */
    status = OpenVspAllocatePortContext(NULL, id, &port);
    if (!NT_SUCCESS(status)) return status;

    WdfSpinLockAcquire(Ctx->PortListLock);
    InsertTailList(&Ctx->PortList, &port->ListEntry);
    if (Ctx->DefaultPort == NULL) Ctx->DefaultPort = port;
    WdfSpinLockRelease(Ctx->PortListLock);

    childList = WdfFdoGetDefaultChildList(Ctx->BusDevice);
    if (childList == NULL) {
        status = STATUS_DEVICE_NOT_READY;
        goto Rollback;
    }

    WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(&desc.Header, sizeof(desc));
    desc.PortId = id;
    /* WdfChildListAddOrUpdateChildDescriptionAsPresent is only valid inside a
       child-list scan. Outside a scan it returns STATUS_INVALID_DEVICE_STATE,
       so bracket the dynamic add with BeginScan/EndScan. */
    WdfChildListBeginScan(childList);
    status = WdfChildListAddOrUpdateChildDescriptionAsPresent(childList, &desc.Header, NULL);
    WdfChildListEndScan(childList);
    if (!NT_SUCCESS(status)) goto Rollback;

    *PortIdOut = id;
    return STATUS_SUCCESS;

Rollback:
    WdfSpinLockAcquire(Ctx->PortListLock);
    if (Ctx->DefaultPort == port) Ctx->DefaultPort = NULL;
    RemoveEntryList(&port->ListEntry);
    WdfSpinLockRelease(Ctx->PortListLock);
    OpenVspDestroyPortContext(port);
    return status;
}

NTSTATUS
OpenVspRemovePort(_In_ POPENVSP_DRIVER_CONTEXT Ctx, _In_ ULONG PortId)
{
    POPENVSP_PORT_CONTEXT port = NULL;
    PLIST_ENTRY entry;
    WDFDEVICE pdo;
    WDFCHILDLIST childList;
    OPENVSP_CHILD_IDENTIFICATION_DESCRIPTION desc;

    WdfSpinLockAcquire(Ctx->PortListLock);
    for (entry = Ctx->PortList.Flink; entry != &Ctx->PortList; entry = entry->Flink) {
        POPENVSP_PORT_CONTEXT p = CONTAINING_RECORD(entry, OPENVSP_PORT_CONTEXT, ListEntry);
        if (p->PortId == PortId) { port = p; break; }
    }
    WdfSpinLockRelease(Ctx->PortListLock);

    if (port == NULL) return STATUS_NOT_FOUND;
    pdo = port->Pdo;

    /* Report the child as missing so PnP tears down its device stack. When the
       function driver is bound, its cleanup callback destroys the port context. */
    WDF_CHILD_IDENTIFICATION_DESCRIPTION_HEADER_INIT(&desc.Header, sizeof(desc));
    desc.PortId = PortId;
    childList = WdfFdoGetDefaultChildList(Ctx->BusDevice);
    if (childList != NULL) {
        /* Same scan-session requirement as the add path above. */
        WdfChildListBeginScan(childList);
        (VOID)WdfChildListUpdateChildDescriptionAsMissing(childList, &desc.Header);
        WdfChildListEndScan(childList);
    }

    if (port->ComDevice == NULL) {
        /* The function driver never bound (port still being enumerated). */
        WdfSpinLockAcquire(Ctx->PortListLock);
        if (Ctx->DefaultPort == port) Ctx->DefaultPort = NULL;
        RemoveEntryList(&port->ListEntry);
        WdfSpinLockRelease(Ctx->PortListLock);
        if (pdo != NULL) WdfPdoMarkMissing(pdo);
        OpenVspDestroyPortContext(port);
        return STATUS_SUCCESS;
    }

    if (pdo != NULL) WdfPdoMarkMissing(pdo);
    return STATUS_SUCCESS;
}
