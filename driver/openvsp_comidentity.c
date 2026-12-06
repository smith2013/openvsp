#include "openvsp_driver.h"
#include <ntstrsafe.h>

#define OPENVSP_SERIAL_DEVICE_MAP L"SERIALCOMM"
#define OPENVSP_COM_LINK_PREFIX L"\\DosDevices\\"
#define OPENVSP_COM_FIRST 10u
#define OPENVSP_COM_LAST 255u

static const GUID OPENVSP_GUID_DEVINTERFACE_COMPORT =
{ 0x86e0d1e0, 0x8089, 0x11d0, { 0x9c, 0xe4, 0x08, 0x00, 0x3e, 0x30, 0x1f, 0x73 } };

/*
 * Assign the COM identity for one port device.
 *
 * Class=Ports packages get their PortName (e.g. "COM7") from the Ports class
 * installer (msports), which also creates the \DosDevices\COM7 symbolic link and
 * the SERIALCOMM legacy mapping. To be robust, this function:
 *   1. exposes the standard GUID_DEVINTERFACE_COMPORT device interface,
 *   2. reads PortName; if it is absent, self-assigns the first free COMn,
 *   3. ensures the \DosDevices\COMn link exists (tolerating a link that msports
 *      already created), and
 *   4. records the SERIALCOMM mapping keyed by the physical PDO name.
 *
 * The COM identity work is intentionally non-fatal: failing to create a link or
 * mapping must not prevent the port device from starting.
 */
NTSTATUS
OpenVspConfigureComIdentity(_In_ WDFDEVICE Device)
{
    NTSTATUS status;
    WDFKEY deviceKey = NULL;
    WDFKEY mapKey = NULL;
    WDFMEMORY pdoMemory = NULL;
    UNICODE_STRING portValueName;
    UNICODE_STRING portName;
    UNICODE_STRING symbolicLink;
    UNICODE_STRING pdoName;
    UNICODE_STRING serialMapName;
    WCHAR portBuffer[16] = {0};
    WCHAR linkBuffer[64] = {0};
    PVOID pdoBuffer = NULL;
    size_t pdoBytes = 0;
    ULONG comNumber;
    BOOLEAN havePortName = FALSE;
    BOOLEAN linkCreated = FALSE;
    BOOLEAN canWrite = TRUE;
    OPENVSP_DEVICE_CONTEXT* context = OpenVspGetDeviceContext(Device);

    RtlInitUnicodeString(&portValueName, L"PortName");
    RtlInitUnicodeString(&serialMapName, OPENVSP_SERIAL_DEVICE_MAP);

    /* Standard COM port device interface; serial applications discover us here. */
    status = WdfDeviceCreateDeviceInterface(Device, &OPENVSP_GUID_DEVINTERFACE_COMPORT, NULL);
    if (!NT_SUCCESS(status)) goto Exit;

    status = WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE,
                                      KEY_QUERY_VALUE | KEY_SET_VALUE,
                                      WDF_NO_OBJECT_ATTRIBUTES, &deviceKey);
    if (status == STATUS_ACCESS_DENIED) {
        canWrite = FALSE;
        status = WdfDeviceOpenRegistryKey(Device, PLUGPLAY_REGKEY_DEVICE,
                                          KEY_QUERY_VALUE, WDF_NO_OBJECT_ATTRIBUTES,
                                          &deviceKey);
    }
    if (!NT_SUCCESS(status)) goto Exit;

    /*
     * The Ports class installer writes PortName for a Class=Ports package. If it
     * is absent (a non-Ports package, or a race during dynamic enumeration),
     * self-assign the first free COMn.
     */
    RtlInitEmptyUnicodeString(&portName, portBuffer, sizeof(portBuffer));
    status = WdfRegistryQueryUnicodeString(deviceKey, &portValueName, NULL, &portName);
    if (NT_SUCCESS(status) && portName.Length != 0) {
        havePortName = TRUE;
    } else {
        for (comNumber = OPENVSP_COM_FIRST; comNumber <= OPENVSP_COM_LAST; comNumber++) {
            status = RtlStringCchPrintfW(portBuffer, RTL_NUMBER_OF(portBuffer),
                                         L"COM%u", comNumber);
            if (!NT_SUCCESS(status)) goto Exit;
            RtlInitUnicodeString(&portName, portBuffer);

            status = RtlStringCchPrintfW(linkBuffer, RTL_NUMBER_OF(linkBuffer),
                                         L"%s%s", OPENVSP_COM_LINK_PREFIX, portBuffer);
            if (!NT_SUCCESS(status)) goto Exit;
            RtlInitUnicodeString(&symbolicLink, linkBuffer);

            status = WdfDeviceCreateSymbolicLink(Device, &symbolicLink);
            if (NT_SUCCESS(status)) {
                havePortName = TRUE;
                linkCreated = TRUE;
                if (canWrite)
                    (VOID)WdfRegistryAssignUnicodeString(deviceKey, &portValueName, &portName);
                break;
            }
            if (status != STATUS_OBJECT_NAME_COLLISION && status != STATUS_OBJECT_NAME_EXISTS)
                goto Exit;
        }
    }

    if (!havePortName) { status = STATUS_INSUFFICIENT_RESOURCES; goto Exit; }

    /* Record the resolved COM identity on the port context so the control
       device can report it back via ENUM_PORTS/GET_PORT_CONFIG (protocol v2). */
    if (context->Port != NULL) {
        status = RtlStringCchCopyW(context->Port->ComName,
                                   RTL_NUMBER_OF(context->Port->ComName),
                                   portName.Buffer);
        if (!NT_SUCCESS(status)) goto Exit;
    }

    /* Ensure the \DosDevices\COMn link exists (idempotent with the loop above
       and with the link msports may already have created). */
    if (!linkCreated) {
        status = RtlStringCchPrintfW(linkBuffer, RTL_NUMBER_OF(linkBuffer),
                                     L"%s%s", OPENVSP_COM_LINK_PREFIX, portName.Buffer);
        if (!NT_SUCCESS(status)) goto Exit;
        RtlInitUnicodeString(&symbolicLink, linkBuffer);
        status = WdfDeviceCreateSymbolicLink(Device, &symbolicLink);
        if (!NT_SUCCESS(status)) {
            if (status == STATUS_OBJECT_NAME_COLLISION || status == STATUS_OBJECT_NAME_EXISTS)
                status = STATUS_SUCCESS;
            else
                goto Exit;
        }
    }

    /* Record the physical PDO name and the SERIALCOMM legacy mapping. */
    status = WdfDeviceAllocAndQueryProperty(Device, DevicePropertyPhysicalDeviceObjectName,
                                            NonPagedPoolNx, WDF_NO_OBJECT_ATTRIBUTES,
                                            &pdoMemory);
    if (NT_SUCCESS(status)) {
        pdoBuffer = WdfMemoryGetBuffer(pdoMemory, &pdoBytes);
        if (pdoBuffer != NULL && pdoBytes >= sizeof(WCHAR)) {
            context->PdoNameMemory = pdoMemory;
            context->PdoName = (PWCHAR)pdoBuffer;
            RtlInitUnicodeString(&pdoName, context->PdoName);
            status = WdfDeviceOpenDevicemapKey(Device, &serialMapName, KEY_SET_VALUE,
                                               WDF_NO_OBJECT_ATTRIBUTES, &mapKey);
            if (NT_SUCCESS(status)) {
                status = WdfRegistryAssignUnicodeString(mapKey, &pdoName, &portName);
                if (NT_SUCCESS(status)) context->CreatedLegacyHardwareKey = TRUE;
            }
        }
    }

    status = STATUS_SUCCESS;

Exit:
    if (mapKey != NULL) WdfRegistryClose(mapKey);
    if (deviceKey != NULL) WdfRegistryClose(deviceKey);
    if (!NT_SUCCESS(status) && pdoMemory != NULL && context->PdoNameMemory == NULL)
        WdfObjectDelete(pdoMemory);
    return status;
}

VOID
OpenVspEvtComDeviceCleanup(_In_ WDFOBJECT Object)
{
    WDFDEVICE device = (WDFDEVICE)Object;
    OPENVSP_DEVICE_CONTEXT* context = OpenVspGetDeviceContext(device);
    OPENVSP_DRIVER_CONTEXT* driverContext = OpenVspGetDriverContext(WdfDeviceGetDriver(device));
    POPENVSP_PORT_CONTEXT port = context->Port;

    if (port != NULL) {
        WdfSpinLockAcquire(driverContext->PortListLock);
        if (driverContext->DefaultPort == port) driverContext->DefaultPort = NULL;
        RemoveEntryList(&port->ListEntry);
        WdfSpinLockRelease(driverContext->PortListLock);
        OpenVspDestroyPortContext(port);
        context->Port = NULL;
    }

    if (context->CreatedLegacyHardwareKey && context->PdoName != NULL) {
        WDFKEY mapKey = NULL;
        UNICODE_STRING mapName;
        UNICODE_STRING valueName;
        RtlInitUnicodeString(&mapName, OPENVSP_SERIAL_DEVICE_MAP);
        RtlInitUnicodeString(&valueName, context->PdoName);
        if (NT_SUCCESS(WdfDeviceOpenDevicemapKey(device, &mapName, KEY_SET_VALUE,
                                                WDF_NO_OBJECT_ATTRIBUTES, &mapKey))) {
            (VOID)WdfRegistryRemoveValue(mapKey, &valueName);
            WdfRegistryClose(mapKey);
        }
        context->CreatedLegacyHardwareKey = FALSE;
    }
    /* PdoNameMemory is parented to this WDFDEVICE and is reclaimed with it. */
}
