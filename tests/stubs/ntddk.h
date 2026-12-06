#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef void VOID;
typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef uint8_t UCHAR;
typedef UCHAR* PUCHAR;
typedef void* PVOID;
typedef wchar_t WCHAR;
typedef WCHAR* PWCHAR;
typedef uint8_t BOOLEAN;
typedef int32_t LONG;
typedef uintptr_t ULONG_PTR;
#define _In_
#define _Inout_
#define _Out_
#define _Out_writes_bytes_(x)
#define _In_reads_bytes_(x)
#define _In_reads_(x)
#define _Outptr_
#define _In_opt_
#define _Out_opt_
typedef void DRIVER_INITIALIZE(void);
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define MAXULONG UINT32_MAX
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)-1)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)-2)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)-3)
#define STATUS_DEVICE_BUSY ((NTSTATUS)-4)
#define STATUS_CANCELLED ((NTSTATUS)-5)
#define NT_SUCCESS(s) ((s) >= 0)
#define RtlCopyMemory(d,s,n) memcpy((d),(s),(n))
#define RtlZeroMemory(d,n) memset((d),0,(n))
#ifndef min
#define min(a,b) ((a) < (b) ? (a) : (b))
#endif
