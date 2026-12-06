#include "openvsp_driver.h"

NTSTATUS
DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;
    WDF_DRIVER_CONFIG config;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFDRIVER driver = WDF_NO_HANDLE;
    WDFDEVICE controlDevice = WDF_NO_HANDLE;

    WDF_DRIVER_CONFIG_INIT(&config, OpenVspEvtDeviceAdd);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, OPENVSP_DRIVER_CONTEXT);
    attributes.EvtCleanupCallback = OpenVspEvtDriverContextCleanup;

    status = WdfDriverCreate(DriverObject, RegistryPath, &attributes,
                             &config, &driver);
    if (!NT_SUCCESS(status)) return status;

    status = OpenVspInitializeSharedContext(driver);
    if (!NT_SUCCESS(status)) return status;

    status = OpenVspCreateControlDevice(driver, &controlDevice);
    if (!NT_SUCCESS(status)) return status;

    return STATUS_SUCCESS;
}

VOID
OpenVspEvtDriverContextCleanup(_In_ WDFOBJECT Object)
{
    WDFDRIVER driver = (WDFDRIVER)Object;
    OpenVspFreeSharedContext(driver);
}

static BOOLEAN
OpenVspDeviceInitIsBus(_In_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDFMEMORY memory = NULL;
    UNICODE_STRING hwid;
    UNICODE_STRING busId;
    BOOLEAN isBus = FALSE;

    status = WdfFdoInitAllocAndQueryProperty(DeviceInit, DevicePropertyHardwareID,
                                             PagedPool, WDF_NO_OBJECT_ATTRIBUTES, &memory);
    if (!NT_SUCCESS(status)) return FALSE;

    RtlInitUnicodeString(&hwid, (PCWSTR)WdfMemoryGetBuffer(memory, NULL));
    RtlInitUnicodeString(&busId, L"Root\\OPENVSPBUS");
    isBus = RtlEqualUnicodeString(&hwid, &busId, TRUE);
    WdfObjectDelete(memory);
    return isBus;
}

/*
 * Resolve the port id from the function PDO's compatible-id list. The bus role
 * appends "Root\OPENVSPPORT\<id>" as a compatible id when it creates each child
 * PDO. Reading it here (from the PDO's registry properties, before the FDO is
 * created) is robust against PnP re-enumeration: no raw DEVICE_OBJECT or
 * physical-device-object-name lifetime assumptions are required. This avoids
 * the WDF_INVALID_HANDLE (WDF_VIOLATION 0x5) bugcheck that the previous
 * pointer-based correlation hit when the child PDO was torn down and re-created
 * during driver binding.
 */
static NTSTATUS
OpenVspExtractPortIdFromDeviceInit(_In_ PWDFDEVICE_INIT DeviceInit, _Out_ ULONG* PortId)
{
    NTSTATUS status;
    WDFMEMORY memory = NULL;
    PWCHAR buffer;
    PWCHAR p;
    PWCHAR end;
    PWCHAR d;
    size_t bytes;
    ULONG id;

    *PortId = 0;
    status = WdfFdoInitAllocAndQueryProperty(DeviceInit, DevicePropertyCompatibleIDs,
                                             PagedPool, WDF_NO_OBJECT_ATTRIBUTES, &memory);
    if (!NT_SUCCESS(status)) return status;

    buffer = (PWCHAR)WdfMemoryGetBuffer(memory, &bytes);
    if (buffer == NULL || bytes < sizeof(WCHAR)) {
        WdfObjectDelete(memory);
        return STATUS_NOT_FOUND;
    }

    for (p = buffer; *p != L'\0'; ) {
        end = p;
        while (*end != L'\0') end++;

        /* Case-sensitive match of "Root\OPENVSPPORT\" (17 characters). */
        if ((ULONG)(end - p) > 17 &&
            p[0] == L'R' && p[1] == L'o' && p[2] == L'o' && p[3] == L't' &&
            p[4] == L'\\' &&
            p[5] == L'O' && p[6] == L'P' && p[7] == L'E' && p[8] == L'N' &&
            p[9] == L'V' && p[10] == L'S' && p[11] == L'P' && p[12] == L'P' &&
            p[13] == L'O' && p[14] == L'R' && p[15] == L'T' && p[16] == L'\\') {
            id = 0;
            d = p + 17;
            while (*d >= L'0' && *d <= L'9') {
                id = id * 10 + (ULONG)(*d - L'0');
                d++;
            }
            if (id != 0 && d == end) {
                WdfObjectDelete(memory);
                *PortId = id;
                return STATUS_SUCCESS;
            }
        }
        p = end + 1;
    }
    WdfObjectDelete(memory);
    return STATUS_NOT_FOUND;
}

static NTSTATUS
OpenVspEvtPortDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDFDEVICE device;
    WDF_OBJECT_ATTRIBUTES attributes;
    OPENVSP_DEVICE_CONTEXT* deviceContext;
    POPENVSP_DRIVER_CONTEXT ctx;
    POPENVSP_PORT_CONTEXT port = NULL;
    ULONG portId = 0;

    /* Resolve the port id from the PDO's compatible-id list before the FDO is
       created (DeviceInit is only valid until WdfDeviceCreate consumes it). */
    status = OpenVspExtractPortIdFromDeviceInit(DeviceInit, &portId);
    if (!NT_SUCCESS(status)) return status;

    ctx = OpenVspGetDriverContext(Driver);
    port = OpenVspFindPortById(ctx, portId);
    if (port == NULL) return STATUS_NOT_FOUND;

    WdfDeviceInitSetDeviceType(DeviceInit, FILE_DEVICE_SERIAL_PORT);
    WdfDeviceInitSetExclusive(DeviceInit, TRUE);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, OPENVSP_DEVICE_CONTEXT);
    attributes.SynchronizationScope = WdfSynchronizationScopeDevice;
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    attributes.EvtCleanupCallback = OpenVspEvtComDeviceCleanup;
    status = WdfDeviceCreate(&DeviceInit, &attributes, &device);
    if (!NT_SUCCESS(status)) return status;

    deviceContext = OpenVspGetDeviceContext(device);
    RtlZeroMemory(deviceContext, sizeof(*deviceContext));
    deviceContext->Device = device;
    /* Zero timeouts mean the conventional blocking serial behavior. The
       current read queue does not yet enforce non-zero COMMTIMEOUTS values. */
    RtlZeroMemory(&deviceContext->Timeouts, sizeof(deviceContext->Timeouts));
    deviceContext->BaudRate = port->BaudRate;
    deviceContext->LineControl = port->LineControl;

    /* Default special characters match the Win32 DCB defaults:
       XON/XOFF software flow control, break/error/event characters. */
    deviceContext->Chars.EofChar = 0;
    deviceContext->Chars.ErrorChar = 0;
    deviceContext->Chars.BreakChar = 0;
    deviceContext->Chars.EventChar = 0;
    deviceContext->Chars.XonChar = 0x11;  /* DC1 */
    deviceContext->Chars.XoffChar = 0x13; /* DC3 */

    deviceContext->Handflow.ControlHandShake = 0;
    deviceContext->Handflow.FlowReplace = 0;
    deviceContext->Handflow.XonLimit = 0;
    deviceContext->Handflow.XoffLimit = 0;

    deviceContext->Port = port;

    status = OpenVspFinalizePortContext(port, device);
    if (!NT_SUCCESS(status)) return status;

    status = OpenVspConfigureComIdentity(device);
    if (!NT_SUCCESS(status)) return status;

    status = OpenVspConfigureComDevice(device);
    if (!NT_SUCCESS(status)) return status;

    return STATUS_SUCCESS;
}

NTSTATUS
OpenVspEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    if (OpenVspDeviceInitIsBus(DeviceInit))
        return OpenVspEvtBusDeviceAdd(Driver, DeviceInit);
    return OpenVspEvtPortDeviceAdd(Driver, DeviceInit);
}
