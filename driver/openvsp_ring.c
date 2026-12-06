#include "openvsp_driver.h"

VOID
OpenVspRingInitialize(_Out_ OPENVSP_RING* Ring, _In_reads_bytes_(Capacity) PUCHAR Buffer, _In_ ULONG Capacity)
{
    Ring->Buffer = Buffer;
    Ring->Capacity = Capacity;
    Ring->Head = 0;
    Ring->Tail = 0;
    Ring->Count = 0;
}

ULONG
OpenVspRingCount(_In_ const OPENVSP_RING* Ring)
{
    return Ring->Count;
}

ULONG
OpenVspRingWrite(_Inout_ OPENVSP_RING* Ring, _In_reads_bytes_(Length) const UCHAR* Source, _In_ ULONG Length)
{
    ULONG available, first, second;
    if (Ring->Buffer == NULL || Ring->Capacity == 0 || Source == NULL || Length == 0) return 0;
    available = Ring->Capacity - Ring->Count;
    if (Length > available) Length = available; /* bounded; never overwrite unread bytes */
    if (Length == 0) return 0;
    first = min(Length, Ring->Capacity - Ring->Tail);
    second = Length - first;
    RtlCopyMemory(Ring->Buffer + Ring->Tail, Source, first);
    if (second != 0) RtlCopyMemory(Ring->Buffer, Source + first, second);
    Ring->Tail = (Ring->Tail + Length) % Ring->Capacity;
    Ring->Count += Length;
    return Length;
}

ULONG
OpenVspRingRead(_Inout_ OPENVSP_RING* Ring, _Out_writes_bytes_(Length) PUCHAR Destination, _In_ ULONG Length)
{
    ULONG first, second;
    if (Ring->Buffer == NULL || Ring->Capacity == 0 || Destination == NULL || Length == 0) return 0;
    if (Length > Ring->Count) Length = Ring->Count;
    if (Length == 0) return 0;
    first = min(Length, Ring->Capacity - Ring->Head);
    second = Length - first;
    RtlCopyMemory(Destination, Ring->Buffer + Ring->Head, first);
    if (second != 0) RtlCopyMemory(Destination + first, Ring->Buffer, second);
    Ring->Head = (Ring->Head + Length) % Ring->Capacity;
    Ring->Count -= Length;
    return Length;
}
