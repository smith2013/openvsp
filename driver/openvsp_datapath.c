/*
 * OpenVSP bounded COM <-> service data path.
 * This module is integrated into the KMDF port of VirtualSerial2; it does not
 * enumerate a COM device by itself. The COM device's device context must be
 * OPENVSP_DEVICE_CONTEXT and each COM endpoint must have an OPENVSP_PORT_CONTEXT
 * allocated (see OpenVspCreatePortContext) before I/O is accepted.
 */
#include "openvsp_driver.h"

static ULONG
OpenVspRingReadLocked(POPENVSP_PORT_CONTEXT Port, OPENVSP_RING* Ring, PUCHAR Buffer, ULONG Length)
{
    ULONG copied;
    WdfSpinLockAcquire(Port->BufferLock);
    copied = OpenVspRingRead(Ring, Buffer, Length);
    WdfSpinLockRelease(Port->BufferLock);
    return copied;
}

static ULONG
OpenVspRingCountLocked(POPENVSP_PORT_CONTEXT Port, OPENVSP_RING* Ring)
{
    ULONG count;
    WdfSpinLockAcquire(Port->BufferLock);
    count = OpenVspRingCount(Ring);
    WdfSpinLockRelease(Port->BufferLock);
    return count;
}

VOID
OpenVspDrainServiceReads(_In_ POPENVSP_PORT_CONTEXT Port)
{
    WDFREQUEST request;
    NTSTATUS status;
    PVOID output;
    size_t outputLength;
    ULONG copied;

    if (Port == NULL || Port->PendingServiceReadQueue == NULL) return;
    for (;;) {
        if (OpenVspRingCountLocked(Port, &Port->AppToService) == 0) return;
        status = WdfIoQueueRetrieveNextRequest(Port->PendingServiceReadQueue, &request);
        if (!NT_SUCCESS(status)) return;
        status = WdfRequestRetrieveOutputBuffer(request, 1, &output, &outputLength);
        if (!NT_SUCCESS(status)) {
            WdfRequestComplete(request, status);
            continue;
        }
        copied = OpenVspRingReadLocked(Port, &Port->AppToService, (PUCHAR)output,
                                       (ULONG)min(outputLength, OPENVSP_MAX_TRANSFER));
        if (copied == 0) {
            /* Requeue to the same manual queue, then recheck to close the wakeup race. */
            status = WdfRequestRequeue(request);
            if (!NT_SUCCESS(status)) WdfRequestComplete(request, status);
            if (OpenVspRingCountLocked(Port, &Port->AppToService) == 0) return;
            continue;
        }
        WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, copied);
        /* Freeing transmit-ring space may admit the oldest pending COM Write. */
        OpenVspDrainComWrites(Port);
        if (OpenVspRingCountLocked(Port, &Port->AppToService) == 0 && Port->ComDevice != NULL)
            OpenVspSignalComEvents(Port->ComDevice, SERIAL_EV_TXEMPTY);
    }
}

/*
 * Read timeout accounting uses KeQueryInterruptTime (100 ns units).  The
 * request remains in the manual queue while incomplete; data arrival, timeout
 * and cancellation compete to retrieve ownership of that queued request.
 */
static ULONGLONG
OpenVspNow100ns(VOID)
{
    return KeQueryInterruptTime();
}

static VOID
OpenVspArmReadTimerLocked(_In_ OPENVSP_READ_REQUEST_CONTEXT* ReadCtx)
{
    ULONGLONG now, due, remainingMs;

    if (ReadCtx->Timer == NULL) return;
    now = OpenVspNow100ns();
    due = 0;

    if (ReadCtx->TotalTimeout100ns != 0)
        due = ReadCtx->StartTime100ns + ReadCtx->TotalTimeout100ns;

    if (ReadCtx->BytesRead != 0 && ReadCtx->IntervalTimeout100ns != 0) {
        ULONGLONG intervalDue = ReadCtx->LastByteTime100ns +
                                ReadCtx->IntervalTimeout100ns;
        if (due == 0 || intervalDue < due) due = intervalDue;
    }

    if (due == 0) {
        WdfTimerStop(ReadCtx->Timer, FALSE);
        return;
    }
    if (due <= now) remainingMs = 1;
    else {
        ULONGLONG remaining100ns = due - now;
        remainingMs = (remaining100ns + 9999ULL) / 10000ULL;
        if (remainingMs == 0) remainingMs = 1;
    }
    WdfTimerStart(ReadCtx->Timer, WDF_REL_TIMEOUT_IN_MS((LONGLONG)remainingMs));
}

static ULONG
OpenVspCopyReadBytesLocked(
    _In_ POPENVSP_PORT_CONTEXT Port,
    _In_ WDFREQUEST Request,
    _Inout_ OPENVSP_READ_REQUEST_CONTEXT* ReadCtx,
    _Out_ NTSTATUS* Status)
{
    PVOID output = NULL;
    size_t outputLength = 0;
    ULONG copied = 0;
    size_t remaining;

    *Status = WdfRequestRetrieveOutputBuffer(Request, 1, &output, &outputLength);
    if (!NT_SUCCESS(*Status)) return 0;

    if (ReadCtx->BytesRead >= ReadCtx->RequestedLength) return 0;
    remaining = ReadCtx->RequestedLength - ReadCtx->BytesRead;
    if (ReadCtx->BytesRead >= outputLength) {
        *Status = STATUS_BUFFER_TOO_SMALL;
        return 0;
    }
    if (remaining > outputLength - ReadCtx->BytesRead)
        remaining = outputLength - ReadCtx->BytesRead;

    copied = OpenVspRingRead(&Port->ServiceToApp,
                             (PUCHAR)output + ReadCtx->BytesRead,
                             (ULONG)min(remaining, (size_t)MAXULONG));
    if (copied != 0) {
        ReadCtx->BytesRead += copied;
        ReadCtx->LastByteTime100ns = OpenVspNow100ns();
    }
    return copied;
}

VOID
OpenVspDrainComReads(_In_ POPENVSP_PORT_CONTEXT Port)
{
    WDFREQUEST request;
    NTSTATUS status;
    OPENVSP_DEVICE_CONTEXT* devCtx;
    OPENVSP_READ_REQUEST_CONTEXT* readCtx;
    ULONG copied;
    BOOLEAN complete;

    if (Port == NULL || Port->ComDevice == NULL) return;
    devCtx = OpenVspGetDeviceContext(Port->ComDevice);
    if (devCtx->PendingComReadQueue == NULL) return;

    for (;;) {
        WdfSpinLockAcquire(Port->BufferLock);
        if (OpenVspRingCount(&Port->ServiceToApp) == 0) {
            WdfSpinLockRelease(Port->BufferLock);
            return;
        }
        status = WdfIoQueueRetrieveNextRequest(devCtx->PendingComReadQueue, &request);
        if (!NT_SUCCESS(status)) {
            WdfSpinLockRelease(Port->BufferLock);
            return;
        }

        readCtx = OpenVspGetReadRequestContext(request);
        copied = OpenVspCopyReadBytesLocked(Port, request, readCtx, &status);
        complete = !NT_SUCCESS(status) ||
                   readCtx->BytesRead >= readCtx->RequestedLength ||
                   readCtx->ImmediateReturn;

        if (!complete) {
            status = WdfRequestRequeue(request);
            if (NT_SUCCESS(status)) OpenVspArmReadTimerLocked(readCtx);
        } else if (readCtx->Timer != NULL) {
            WdfTimerStop(readCtx->Timer, FALSE);
        }
        WdfSpinLockRelease(Port->BufferLock);

        if (!NT_SUCCESS(status)) {
            WdfRequestCompleteWithInformation(request, status, readCtx->BytesRead);
        } else if (complete) {
            WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, readCtx->BytesRead);
        } else {
            /* If ring data remains, continue with the next pending read. */
            if (OpenVspRingCountLocked(Port, &Port->ServiceToApp) == 0) return;
        }
        UNREFERENCED_PARAMETER(copied);
    }
}

VOID
OpenVspEvtReadTimeout(_In_ WDFTIMER Timer)
{
    WDFREQUEST request = (WDFREQUEST)WdfTimerGetParentObject(Timer);
    OPENVSP_READ_REQUEST_CONTEXT* readCtx = OpenVspGetReadRequestContext(request);
    WDFDEVICE device = WdfIoQueueGetDevice(readCtx->Queue);
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    WDFREQUEST retrieved = NULL;
    NTSTATUS status;
    ULONGLONG now, totalDue, intervalDue;
    BOOLEAN expired = FALSE;

    WdfSpinLockAcquire(port->BufferLock);
    status = WdfIoQueueRetrieveFoundRequest(readCtx->Queue, request, &retrieved);
    if (NT_SUCCESS(status)) {
        /* Consume bytes that arrived before the timeout callback acquired the lock. */
        (VOID)OpenVspCopyReadBytesLocked(port, retrieved, readCtx, &status);
        now = OpenVspNow100ns();
        totalDue = readCtx->TotalTimeout100ns == 0 ? 0 :
                   readCtx->StartTime100ns + readCtx->TotalTimeout100ns;
        intervalDue = (readCtx->BytesRead == 0 || readCtx->IntervalTimeout100ns == 0) ? 0 :
                      readCtx->LastByteTime100ns + readCtx->IntervalTimeout100ns;
        expired = (totalDue != 0 && now >= totalDue) ||
                  (intervalDue != 0 && now >= intervalDue);

        if (!expired && NT_SUCCESS(status) &&
            readCtx->BytesRead < readCtx->RequestedLength) {
            status = WdfRequestRequeue(retrieved);
            if (NT_SUCCESS(status)) OpenVspArmReadTimerLocked(readCtx);
            retrieved = NULL;
        } else if (readCtx->Timer != NULL) {
            WdfTimerStop(readCtx->Timer, FALSE);
        }
    }
    WdfSpinLockRelease(port->BufferLock);

    if (retrieved != NULL) {
        if (!NT_SUCCESS(status))
            WdfRequestCompleteWithInformation(retrieved, status, readCtx->BytesRead);
        else if (readCtx->BytesRead >= readCtx->RequestedLength)
            WdfRequestCompleteWithInformation(retrieved, STATUS_SUCCESS, readCtx->BytesRead);
        else
            WdfRequestCompleteWithInformation(retrieved, STATUS_TIMEOUT, readCtx->BytesRead);
    }
}

VOID
OpenVspEvtComReadCanceled(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request)
{
    OPENVSP_READ_REQUEST_CONTEXT* readCtx = OpenVspGetReadRequestContext(Request);
    UNREFERENCED_PARAMETER(Queue);
    if (readCtx->Timer != NULL) WdfTimerStop(readCtx->Timer, FALSE);
    WdfRequestCompleteWithInformation(Request, STATUS_CANCELLED, readCtx->BytesRead);
}

VOID
OpenVspEvtComIoRead(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    OPENVSP_READ_REQUEST_CONTEXT* readCtx = NULL;
    WDF_OBJECT_ATTRIBUTES requestAttributes, timerAttributes;
    WDF_TIMER_CONFIG timerConfig;
    PVOID output = NULL;
    size_t outputLength = 0;
    NTSTATUS status;
    BOOLEAN immediate;
    ULONGLONG totalMs;
    ULONG copied;

    if (Length == 0) {
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, 0);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(Request, 1, &output, &outputLength);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(Request, status);
        return;
    }

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&requestAttributes, OPENVSP_READ_REQUEST_CONTEXT);
    status = WdfObjectAllocateContext(Request, &requestAttributes, (PVOID*)&readCtx);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(Request, status);
        return;
    }
    RtlZeroMemory(readCtx, sizeof(*readCtx));
    readCtx->Queue = devCtx->PendingComReadQueue;
    readCtx->RequestedLength = min(Length, outputLength);
    readCtx->StartTime100ns = OpenVspNow100ns();

    WdfSpinLockAcquire(port->BufferLock);
    readCtx->IntervalTimeout100ns =
        (devCtx->Timeouts.ReadIntervalTimeout == 0 ||
         devCtx->Timeouts.ReadIntervalTimeout == MAXULONG) ? 0 :
        (ULONGLONG)devCtx->Timeouts.ReadIntervalTimeout * 10000ULL;
    if (readCtx->RequestedLength > MAXULONG)
        readCtx->RequestedLength = MAXULONG;

    immediate = devCtx->Timeouts.ReadIntervalTimeout == MAXULONG &&
                (devCtx->Timeouts.ReadTotalTimeoutMultiplier == 0 ||
                 devCtx->Timeouts.ReadTotalTimeoutMultiplier == MAXULONG);
    if (devCtx->Timeouts.ReadIntervalTimeout == MAXULONG &&
        devCtx->Timeouts.ReadTotalTimeoutMultiplier == MAXULONG) {
        totalMs = devCtx->Timeouts.ReadTotalTimeoutConstant;
    } else if (devCtx->Timeouts.ReadIntervalTimeout == MAXULONG) {
        totalMs = devCtx->Timeouts.ReadTotalTimeoutConstant;
    } else {
        totalMs = (ULONGLONG)devCtx->Timeouts.ReadTotalTimeoutMultiplier *
                  (ULONGLONG)readCtx->RequestedLength +
                  (ULONGLONG)devCtx->Timeouts.ReadTotalTimeoutConstant;
    }
    /* Keep the conversion to 100 ns units within the timer's signed range. */
    if (totalMs > (ULONGLONG)(MAXULONG - 1))
        totalMs = (ULONGLONG)(MAXULONG - 1);
    readCtx->TotalTimeout100ns = totalMs * 10000ULL;
    readCtx->ImmediateReturn = immediate;

    copied = OpenVspCopyReadBytesLocked(port, Request, readCtx, &status);
    if (!NT_SUCCESS(status)) {
        WdfSpinLockRelease(port->BufferLock);
        WdfRequestComplete(Request, status);
        return;
    }
    if (readCtx->BytesRead >= readCtx->RequestedLength ||
        (immediate && (readCtx->BytesRead != 0 || readCtx->TotalTimeout100ns == 0))) {
        WdfSpinLockRelease(port->BufferLock);
        WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, readCtx->BytesRead);
        return;
    }

    if (readCtx->TotalTimeout100ns != 0 || readCtx->IntervalTimeout100ns != 0) {
        WDF_TIMER_CONFIG_INIT(&timerConfig, OpenVspEvtReadTimeout);
        WDF_OBJECT_ATTRIBUTES_INIT(&timerAttributes);
        timerAttributes.ParentObject = Request;
        status = WdfTimerCreate(&timerConfig, &timerAttributes, &readCtx->Timer);
        if (!NT_SUCCESS(status)) {
            WdfSpinLockRelease(port->BufferLock);
            WdfRequestComplete(Request, status);
            return;
        }
    }

    status = WdfRequestForwardToIoQueue(Request, devCtx->PendingComReadQueue);
    if (NT_SUCCESS(status)) OpenVspArmReadTimerLocked(readCtx);
    WdfSpinLockRelease(port->BufferLock);

    if (!NT_SUCCESS(status)) WdfRequestComplete(Request, status);
    UNREFERENCED_PARAMETER(copied);
}

/*
 * Pending COM writes are kept in a manual FIFO queue. A request is completed
 * only when its complete payload fits in AppToService; this avoids partial
 * WriteFile completion and preserves request ordering. Requests larger than
 * the bounded ring are rejected because they can never be admitted atomically.
 */
VOID
OpenVspDrainComWrites(_In_ POPENVSP_PORT_CONTEXT Port)
{
    WDFREQUEST found = NULL, request = NULL;
    PVOID input = NULL;
    size_t inputLength = 0;
    NTSTATUS status;
    ULONG written;
    OPENVSP_WRITE_REQUEST_CONTEXT* writeCtx;

    if (Port == NULL || Port->ComDevice == NULL) return;
    for (;;) {
        WdfSpinLockAcquire(Port->BufferLock);
        status = WdfIoQueueFindRequest(
            OpenVspGetDeviceContext(Port->ComDevice)->PendingComWriteQueue,
            NULL, NULL, NULL, &found);
        if (!NT_SUCCESS(status)) {
            WdfSpinLockRelease(Port->BufferLock);
            return;
        }
        writeCtx = OpenVspGetWriteRequestContext(found);
        if (writeCtx->RequestedLength > Port->AppToService.Capacity) {
            status = WdfIoQueueRetrieveFoundRequest(
                OpenVspGetDeviceContext(Port->ComDevice)->PendingComWriteQueue,
                found, &request);
            if (NT_SUCCESS(status) && writeCtx->Timer != NULL)
                WdfTimerStop(writeCtx->Timer, FALSE);
            WdfSpinLockRelease(Port->BufferLock);
            if (NT_SUCCESS(status)) WdfRequestComplete(request, STATUS_INVALID_BUFFER_SIZE);
            continue;
        }
        if (Port->AppToService.Capacity - OpenVspRingCount(&Port->AppToService) <
            writeCtx->RequestedLength) {
            WdfSpinLockRelease(Port->BufferLock);
            return; /* wait for the service to drain AppToService */
        }
        status = WdfIoQueueRetrieveFoundRequest(
            OpenVspGetDeviceContext(Port->ComDevice)->PendingComWriteQueue,
            found, &request);
        if (!NT_SUCCESS(status)) {
            WdfSpinLockRelease(Port->BufferLock);
            continue; /* cancellation/timeout won the queue ownership race */
        }
        writeCtx = OpenVspGetWriteRequestContext(request);
        status = WdfRequestRetrieveInputBuffer(request, 1, &input, &inputLength);
        written = 0;
        if (NT_SUCCESS(status)) {
            written = OpenVspRingWrite(&Port->AppToService, (const UCHAR*)input,
                                       (ULONG)min(inputLength, MAXULONG));
            if (written != writeCtx->RequestedLength) status = STATUS_INTERNAL_ERROR;
        }
        if (writeCtx->Timer != NULL) WdfTimerStop(writeCtx->Timer, FALSE);
        WdfSpinLockRelease(Port->BufferLock);
        WdfRequestCompleteWithInformation(request, status,
                                          NT_SUCCESS(status) ? written : 0);
    }
}

VOID
OpenVspEvtWriteTimeout(_In_ WDFTIMER Timer)
{
    WDFREQUEST request = (WDFREQUEST)WdfTimerGetParentObject(Timer);
    OPENVSP_WRITE_REQUEST_CONTEXT* writeCtx = OpenVspGetWriteRequestContext(request);
    WDFQUEUE queue = writeCtx->Queue;
    WDFDEVICE device = WdfIoQueueGetDevice(queue);
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    WDFREQUEST retrieved = NULL;
    NTSTATUS status;

    WdfSpinLockAcquire(port->BufferLock);
    status = WdfIoQueueRetrieveFoundRequest(queue, request, &retrieved);
    WdfSpinLockRelease(port->BufferLock);
    if (NT_SUCCESS(status) && retrieved != NULL)
        WdfRequestCompleteWithInformation(retrieved, STATUS_TIMEOUT, 0);
}

VOID
OpenVspEvtComWriteCanceled(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request)
{
    OPENVSP_WRITE_REQUEST_CONTEXT* writeCtx = OpenVspGetWriteRequestContext(Request);
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    WdfSpinLockAcquire(port->BufferLock);
    if (writeCtx->Timer != NULL) WdfTimerStop(writeCtx->Timer, FALSE);
    WdfSpinLockRelease(port->BufferLock);
    WdfRequestCompleteWithInformation(Request, STATUS_CANCELLED, 0);
}

VOID
OpenVspEvtComIoWrite(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request, _In_ size_t Length)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    OPENVSP_WRITE_REQUEST_CONTEXT* writeCtx = NULL;
    WDF_OBJECT_ATTRIBUTES requestAttributes, timerAttributes;
    WDF_TIMER_CONFIG timerConfig;
    PVOID input = NULL;
    size_t inputLength = 0;
    ULONGLONG timeoutMs;
    NTSTATUS status;

    if (Length == 0) { WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, 0); return; }
    status = WdfRequestRetrieveInputBuffer(Request, 1, &input, &inputLength);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&requestAttributes, OPENVSP_WRITE_REQUEST_CONTEXT);
    status = WdfObjectAllocateContext(Request, &requestAttributes, (PVOID*)&writeCtx);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }
    RtlZeroMemory(writeCtx, sizeof(*writeCtx));
    writeCtx->Queue = devCtx->PendingComWriteQueue;
    writeCtx->RequestedLength = min(Length, inputLength);
    writeCtx->StartTime100ns = KeQueryInterruptTime();

    WdfSpinLockAcquire(port->BufferLock);
    if (writeCtx->RequestedLength > port->AppToService.Capacity) {
        WdfSpinLockRelease(port->BufferLock);
        WdfRequestComplete(Request, STATUS_INVALID_BUFFER_SIZE);
        return;
    }
    timeoutMs = (ULONGLONG)devCtx->Timeouts.WriteTotalTimeoutMultiplier *
                (ULONGLONG)writeCtx->RequestedLength +
                (ULONGLONG)devCtx->Timeouts.WriteTotalTimeoutConstant;
    if (timeoutMs > (ULONGLONG)(MAXULONG - 1)) timeoutMs = (ULONGLONG)(MAXULONG - 1);
    writeCtx->TotalTimeout100ns = timeoutMs * 10000ULL;
    WdfSpinLockRelease(port->BufferLock);

    if (writeCtx->TotalTimeout100ns != 0) {
        WDF_TIMER_CONFIG_INIT(&timerConfig, OpenVspEvtWriteTimeout);
        WDF_OBJECT_ATTRIBUTES_INIT(&timerAttributes);
        timerAttributes.ParentObject = Request;
        status = WdfTimerCreate(&timerConfig, &timerAttributes, &writeCtx->Timer);
        if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }
    }

    WdfSpinLockAcquire(port->BufferLock);
    status = WdfRequestForwardToIoQueue(Request, devCtx->PendingComWriteQueue);
    if (NT_SUCCESS(status) && writeCtx->Timer != NULL)
        WdfTimerStart(writeCtx->Timer, WDF_REL_TIMEOUT_IN_MS((LONGLONG)timeoutMs));
    WdfSpinLockRelease(port->BufferLock);
    if (!NT_SUCCESS(status)) { WdfRequestComplete(Request, status); return; }
    OpenVspDrainComWrites(port);
    OpenVspDrainServiceReads(port);
}

NTSTATUS
OpenVspConfigureComDevice(_In_ WDFDEVICE Device)
{
    NTSTATUS status;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_OBJECT_ATTRIBUTES queueAttributes;
    WDFQUEUE rwQueue, pendingReadQueue, pendingWriteQueue;
    OPENVSP_DEVICE_CONTEXT* deviceCtx = OpenVspGetDeviceContext(Device);

    deviceCtx->Device = Device;
    deviceCtx->PendingComReadQueue = NULL;
    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoRead = OpenVspEvtComIoRead;
    queueConfig.EvtIoWrite = OpenVspEvtComIoWrite;
    WDF_OBJECT_ATTRIBUTES_INIT(&queueAttributes);
    status = WdfIoQueueCreate(Device, &queueConfig, &queueAttributes, &rwQueue);
    if (!NT_SUCCESS(status)) return status;
    status = WdfDeviceConfigureRequestDispatching(Device, rwQueue, WdfRequestTypeRead);
    if (!NT_SUCCESS(status)) return status;
    status = WdfDeviceConfigureRequestDispatching(Device, rwQueue, WdfRequestTypeWrite);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchManual);
    queueConfig.EvtIoCanceledOnQueue = OpenVspEvtComReadCanceled;
    status = WdfIoQueueCreate(Device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &pendingReadQueue);
    if (!NT_SUCCESS(status)) return status;
    deviceCtx->PendingComReadQueue = pendingReadQueue;

    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchManual);
    queueConfig.EvtIoCanceledOnQueue = OpenVspEvtComWriteCanceled;
    status = WdfIoQueueCreate(Device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &pendingWriteQueue);
    if (!NT_SUCCESS(status)) return status;
    deviceCtx->PendingComWriteQueue = pendingWriteQueue;

    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchManual);
    queueConfig.EvtIoCanceledOnQueue = OpenVspEvtWaitMaskCanceled;
    status = WdfIoQueueCreate(Device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &deviceCtx->WaitMaskQueue);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoDeviceControl = OpenVspEvtComIoDeviceControl;
    status = WdfIoQueueCreate(Device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES,
                              &deviceCtx->DefaultQueue);
    if (!NT_SUCCESS(status)) return status;

    return STATUS_SUCCESS;
}
