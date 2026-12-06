#include "openvsp_driver.h"

VOID
OpenVspSignalComEvents(_In_ WDFDEVICE Device, _In_ ULONG Events)
{
    OPENVSP_DEVICE_CONTEXT* devCtx = OpenVspGetDeviceContext(Device);
    POPENVSP_PORT_CONTEXT port = devCtx->Port;
    WDFREQUEST request = NULL;
    PVOID output = NULL;
    size_t outputLength = 0;
    ULONG occurred = 0;
    NTSTATUS status;

    WdfSpinLockAcquire(port->BufferLock);
    devCtx->PendingEvents |= (Events & devCtx->WaitMask);
    if (devCtx->PendingEvents != 0 && devCtx->WaitMaskQueue != NULL) {
        status = WdfIoQueueRetrieveNextRequest(devCtx->WaitMaskQueue, &request);
        if (NT_SUCCESS(status)) {
            occurred = devCtx->PendingEvents & devCtx->WaitMask;
            devCtx->PendingEvents &= ~occurred;
            InterlockedExchange(&devCtx->WaitRequestPending, 0);
        }
    }
    WdfSpinLockRelease(port->BufferLock);

    if (request != NULL) {
        status = WdfRequestRetrieveOutputBuffer(request, sizeof(ULONG), &output, &outputLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(output, &occurred, sizeof(occurred));
            WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(ULONG));
        } else {
            WdfRequestComplete(request, status);
        }
    }
}

VOID
OpenVspEvtWaitMaskCanceled(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    OPENVSP_DEVICE_CONTEXT* ctx = OpenVspGetDeviceContext(device);
    InterlockedExchange(&ctx->WaitRequestPending, 0);
    WdfRequestComplete(Request, STATUS_CANCELLED);
}

VOID
OpenVspEvtComIoDeviceControl(_In_ WDFQUEUE Queue, _In_ WDFREQUEST Request,
                             _In_ size_t OutputBufferLength, _In_ size_t InputBufferLength,
                             _In_ ULONG IoControlCode)
{
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    OPENVSP_DEVICE_CONTEXT* ctx = OpenVspGetDeviceContext(device);
    POPENVSP_PORT_CONTEXT port = ctx->Port;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    PVOID buffer = NULL;
    size_t bufferLength = 0;
    ULONG_PTR information = 0;
    WDFREQUEST pendingWait = NULL;
    ULONG zero = 0;

    switch (IoControlCode) {
    case IOCTL_SERIAL_GET_TIMEOUTS:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_TIMEOUTS), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            WdfSpinLockAcquire(port->BufferLock);
            RtlCopyMemory(buffer, &ctx->Timeouts, sizeof(SERIAL_TIMEOUTS));
            WdfSpinLockRelease(port->BufferLock);
            information = sizeof(SERIAL_TIMEOUTS);
        }
        break;

    case IOCTL_SERIAL_SET_TIMEOUTS:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_TIMEOUTS), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_TIMEOUTS* requested = (SERIAL_TIMEOUTS*)buffer;
            /* Win32 serial contract rejects the ambiguous MAXULONG/MAXULONG read pair. */
            if (requested->ReadIntervalTimeout == MAXULONG &&
                requested->ReadTotalTimeoutConstant == MAXULONG) {
                status = STATUS_INVALID_PARAMETER;
            } else {
                WdfSpinLockAcquire(port->BufferLock);
                RtlCopyMemory(&ctx->Timeouts, requested, sizeof(SERIAL_TIMEOUTS));
                WdfSpinLockRelease(port->BufferLock);
            }
        }
        break;

    case IOCTL_SERIAL_PURGE:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            ULONG purgeMask = *(ULONG*)buffer;
            const ULONG validMask = SERIAL_PURGE_RXABORT | SERIAL_PURGE_RXCLEAR |
                                    SERIAL_PURGE_TXABORT | SERIAL_PURGE_TXCLEAR;
            if (purgeMask == 0 || (purgeMask & ~validMask) != 0) {
                status = STATUS_INVALID_PARAMETER;
                break;
            }

            /* TXABORT cancels writes that have not yet entered the transmit ring. */
            if ((purgeMask & SERIAL_PURGE_TXABORT) != 0 && ctx->PendingComWriteQueue != NULL) {
                for (;;) {
                    WDFREQUEST pendingWrite = NULL;
                    OPENVSP_WRITE_REQUEST_CONTEXT* writeContext = NULL;
                    WdfSpinLockAcquire(port->BufferLock);
                    status = WdfIoQueueRetrieveNextRequest(ctx->PendingComWriteQueue, &pendingWrite);
                    if (NT_SUCCESS(status)) {
                        writeContext = OpenVspGetWriteRequestContext(pendingWrite);
                        if (writeContext->Timer != NULL) WdfTimerStop(writeContext->Timer, FALSE);
                    }
                    WdfSpinLockRelease(port->BufferLock);
                    if (!NT_SUCCESS(status)) break;
                    WdfRequestCompleteWithInformation(pendingWrite, STATUS_CANCELLED, 0);
                }
                status = STATUS_SUCCESS;
            }

            /* RXABORT cancels queued COM reads; stop each request timer before completion. */
            if ((purgeMask & SERIAL_PURGE_RXABORT) != 0 && ctx->PendingComReadQueue != NULL) {
                for (;;) {
                    WDFREQUEST pendingRead = NULL;
                    OPENVSP_READ_REQUEST_CONTEXT* readContext = NULL;
                    WdfSpinLockAcquire(port->BufferLock);
                    status = WdfIoQueueRetrieveNextRequest(ctx->PendingComReadQueue, &pendingRead);
                    if (NT_SUCCESS(status)) {
                        readContext = OpenVspGetReadRequestContext(pendingRead);
                        if (readContext->Timer != NULL) WdfTimerStop(readContext->Timer, FALSE);
                    }
                    WdfSpinLockRelease(port->BufferLock);
                    if (!NT_SUCCESS(status)) break;
                    WdfRequestComplete(pendingRead, STATUS_CANCELLED);
                }
                status = STATUS_SUCCESS; /* STATUS_NO_MORE_ENTRIES is normal queue exhaustion */
            }

            WdfSpinLockAcquire(port->BufferLock);
            if ((purgeMask & SERIAL_PURGE_RXCLEAR) != 0) {
                ctx->SerialErrors = 0;
                port->ServiceToApp.Head = 0;
                port->ServiceToApp.Tail = 0;
                port->ServiceToApp.Count = 0;
                ctx->PendingEvents &= ~SERIAL_EV_RXCHAR;
            }
            if ((purgeMask & SERIAL_PURGE_TXCLEAR) != 0) {
                port->AppToService.Head = 0;
                port->AppToService.Tail = 0;
                port->AppToService.Count = 0;
                ctx->PendingEvents &= ~SERIAL_EV_TXEMPTY;
            }
            WdfSpinLockRelease(port->BufferLock);
            status = STATUS_SUCCESS;
            information = sizeof(ULONG);
            if ((purgeMask & SERIAL_PURGE_TXCLEAR) != 0 &&
                (purgeMask & SERIAL_PURGE_TXABORT) == 0)
                OpenVspDrainComWrites(port);
            if ((purgeMask & SERIAL_PURGE_TXCLEAR) != 0 &&
                (purgeMask & SERIAL_PURGE_TXABORT) == 0)
                OpenVspDrainServiceReads(port);
        }
        break;

    case IOCTL_SERIAL_GET_COMMSTATUS:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_STATUS), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_STATUS serialStatus;
            RtlZeroMemory(&serialStatus, sizeof(serialStatus));
            WdfSpinLockAcquire(port->BufferLock);
            serialStatus.Errors = ctx->SerialErrors;
            serialStatus.AmountInInQueue = OpenVspRingCount(&port->ServiceToApp);
            serialStatus.AmountInOutQueue = OpenVspRingCount(&port->AppToService);
            ctx->SerialErrors = 0; /* Windows serial contract: report-and-clear accumulated errors. */
            WdfSpinLockRelease(port->BufferLock);
            RtlCopyMemory(buffer, &serialStatus, sizeof(serialStatus));
            information = sizeof(serialStatus);
        }
        break;

    case IOCTL_SERIAL_GET_PROPERTIES:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_COMMPROP), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_COMMPROP properties;
            RtlZeroMemory(&properties, sizeof(properties));
            properties.PacketLength = sizeof(properties);
            properties.PacketVersion = 2;
            properties.ServiceMask = SERIAL_SP_SERIALCOMM;
            properties.MaxTxQueue = port->AppToService.Capacity;
            properties.MaxRxQueue = port->ServiceToApp.Capacity;
            properties.MaxBaud = 4000000; /* user-programmable virtual line rate */
            properties.ProvSubType = SERIAL_SP_RS232;
            properties.ProvCapabilities = 0; /* no physical modem/flow-control signals advertised */
            properties.SettableParams = SERIAL_SP_BAUD | SERIAL_SP_DATABITS |
                                        SERIAL_SP_STOPBITS | SERIAL_SP_PARITY;
            properties.SettableBaud = SERIAL_BAUD_USER;
            properties.SettableData = SERIAL_DATABITS_5 | SERIAL_DATABITS_6 |
                                      SERIAL_DATABITS_7 | SERIAL_DATABITS_8;
            properties.SettableStopParity = SERIAL_STOPBITS_10 | SERIAL_STOPBITS_15 |
                                            SERIAL_STOPBITS_20 | SERIAL_PARITY_NONE |
                                            SERIAL_PARITY_ODD | SERIAL_PARITY_EVEN |
                                            SERIAL_PARITY_MARK | SERIAL_PARITY_SPACE;
            WdfSpinLockAcquire(port->BufferLock);
            properties.CurrentTxQueue = OpenVspRingCount(&port->AppToService);
            properties.CurrentRxQueue = OpenVspRingCount(&port->ServiceToApp);
            WdfSpinLockRelease(port->BufferLock);
            RtlCopyMemory(buffer, &properties, sizeof(properties));
            information = sizeof(properties);
        }
        break;

    case IOCTL_SERIAL_GET_BAUD_RATE:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(buffer, &ctx->BaudRate, sizeof(SERIAL_BAUD_RATE));
            information = sizeof(SERIAL_BAUD_RATE);
        }
        break;

    case IOCTL_SERIAL_SET_BAUD_RATE:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_BAUD_RATE), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_BAUD_RATE* rate = (SERIAL_BAUD_RATE*)buffer;
            if (rate->BaudRate == 0 || rate->BaudRate > 4000000) status = STATUS_INVALID_PARAMETER;
            else ctx->BaudRate = *rate;
        }
        break;

    case IOCTL_SERIAL_GET_LINE_CONTROL:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(buffer, &ctx->LineControl, sizeof(SERIAL_LINE_CONTROL));
            information = sizeof(SERIAL_LINE_CONTROL);
        }
        break;

    case IOCTL_SERIAL_SET_LINE_CONTROL:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_LINE_CONTROL), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_LINE_CONTROL* line = (SERIAL_LINE_CONTROL*)buffer;
            if (line->WordLength < 5 || line->WordLength > 8 || line->StopBits > STOP_BITS_2 ||
                (line->WordLength == 5 && line->StopBits == STOP_BITS_2) || line->Parity > SPACE_PARITY)
                status = STATUS_INVALID_PARAMETER;
            else ctx->LineControl = *line;
        }
        break;

    case IOCTL_SERIAL_GET_WAIT_MASK:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            WdfSpinLockAcquire(port->BufferLock);
            *(ULONG*)buffer = ctx->WaitMask;
            WdfSpinLockRelease(port->BufferLock);
            information = sizeof(ULONG);
        }
        break;

    case IOCTL_SERIAL_SET_WAIT_MASK:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            ULONG requestedMask = *(ULONG*)buffer;
            WdfSpinLockAcquire(port->BufferLock);
            ctx->WaitMask = requestedMask;
            ctx->PendingEvents = 0;
            if (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(ctx->WaitMaskQueue, &pendingWait)))
                InterlockedExchange(&ctx->WaitRequestPending, 0);
            WdfSpinLockRelease(port->BufferLock);
            if (pendingWait != NULL) {
                PVOID pendingOutput = NULL;
                size_t pendingLength = 0;
                NTSTATUS copyStatus = WdfRequestRetrieveOutputBuffer(pendingWait, sizeof(ULONG), &pendingOutput, &pendingLength);
                if (NT_SUCCESS(copyStatus)) {
                    RtlCopyMemory(pendingOutput, &zero, sizeof(zero));
                    WdfRequestCompleteWithInformation(pendingWait, STATUS_SUCCESS, sizeof(ULONG));
                } else WdfRequestComplete(pendingWait, copyStatus);
            }
        }
        break;

    case IOCTL_SERIAL_WAIT_ON_MASK:
        if (OutputBufferLength < sizeof(ULONG)) { status = STATUS_BUFFER_TOO_SMALL; break; }
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (!NT_SUCCESS(status)) break;
        WdfSpinLockAcquire(port->BufferLock);
        if (ctx->WaitMask == 0) {
            status = STATUS_INVALID_PARAMETER;
        } else if ((ctx->PendingEvents & ctx->WaitMask) != 0) {
            ULONG occurred = ctx->PendingEvents & ctx->WaitMask;
            ctx->PendingEvents &= ~occurred;
            RtlCopyMemory(buffer, &occurred, sizeof(occurred));
            information = sizeof(ULONG);
            status = STATUS_SUCCESS;
        } else if (InterlockedCompareExchange(&ctx->WaitRequestPending, 1, 0) != 0) {
            status = STATUS_INVALID_PARAMETER; /* one outstanding wait per COM handle */
        } else {
            status = WdfRequestForwardToIoQueue(Request, ctx->WaitMaskQueue);
            if (NT_SUCCESS(status)) {
                WdfSpinLockRelease(port->BufferLock);
                return; /* completed by event, SET_WAIT_MASK, or cancellation */
            }
            InterlockedExchange(&ctx->WaitRequestPending, 0);
        }
        WdfSpinLockRelease(port->BufferLock);
        break;

    case IOCTL_SERIAL_GET_MODEMSTATUS:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) { *(ULONG*)buffer = 0; information = sizeof(ULONG); }
        break;
    case IOCTL_SERIAL_SET_DTR: ctx->ModemControl |= SERIAL_DTR_STATE; status = STATUS_SUCCESS; break;
    case IOCTL_SERIAL_CLR_DTR: ctx->ModemControl &= ~SERIAL_DTR_STATE; status = STATUS_SUCCESS; break;
    case IOCTL_SERIAL_SET_RTS: ctx->ModemControl |= SERIAL_RTS_STATE; status = STATUS_SUCCESS; break;
    case IOCTL_SERIAL_CLR_RTS: ctx->ModemControl &= ~SERIAL_RTS_STATE; status = STATUS_SUCCESS; break;

    case IOCTL_SERIAL_GET_DTRRTS:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            *(ULONG*)buffer = ctx->ModemControl & (SERIAL_DTR_STATE | SERIAL_RTS_STATE);
            information = sizeof(ULONG);
        }
        break;

    case IOCTL_SERIAL_GET_MODEM_CONTROL:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            *(ULONG*)buffer = ctx->ModemControl;
            information = sizeof(ULONG);
        }
        break;

    case IOCTL_SERIAL_SET_MODEM_CONTROL:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            ULONG requested = *(ULONG*)buffer;
            ctx->ModemControl = (ctx->ModemControl & ~(SERIAL_DTR_STATE | SERIAL_RTS_STATE)) |
                                (requested & (SERIAL_DTR_STATE | SERIAL_RTS_STATE));
        }
        break;

    case IOCTL_SERIAL_SET_QUEUE_SIZE:
        /* The data-path rings are fixed at OPENVSP_RING_CAPACITY; accept any
           requested size (like Win32 SetupComm) and report success. */
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_QUEUE_SIZE), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) status = STATUS_SUCCESS;
        break;

    case IOCTL_SERIAL_GET_CHARS:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_CHARS), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(buffer, &ctx->Chars, sizeof(SERIAL_CHARS));
            information = sizeof(SERIAL_CHARS);
        }
        break;

    case IOCTL_SERIAL_SET_CHARS:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_CHARS), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            SERIAL_CHARS* chars = (SERIAL_CHARS*)buffer;
            /* Win32 serial contract: XON and XOFF characters must differ. */
            if (chars->XonChar == chars->XoffChar) status = STATUS_INVALID_PARAMETER;
            else ctx->Chars = *chars;
        }
        break;

    case IOCTL_SERIAL_GET_HANDFLOW:
        status = WdfRequestRetrieveOutputBuffer(Request, sizeof(SERIAL_HANDFLOW), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) {
            RtlCopyMemory(buffer, &ctx->Handflow, sizeof(SERIAL_HANDFLOW));
            information = sizeof(SERIAL_HANDFLOW);
        }
        break;

    case IOCTL_SERIAL_SET_HANDFLOW:
        status = WdfRequestRetrieveInputBuffer(Request, sizeof(SERIAL_HANDFLOW), &buffer, &bufferLength);
        if (NT_SUCCESS(status)) ctx->Handflow = *(SERIAL_HANDFLOW*)buffer;
        break;

    case IOCTL_SERIAL_SET_BREAK_ON:
    case IOCTL_SERIAL_SET_BREAK_OFF:
    case IOCTL_SERIAL_IMMEDIATE_CHAR:
    case IOCTL_SERIAL_RESET_DEVICE:
    case IOCTL_SERIAL_SET_XOFF:
    case IOCTL_SERIAL_SET_XON:
    case IOCTL_SERIAL_XOFF_COUNTER:
        /* No-op for a virtual line: no physical break/immediate-char state. */
        status = STATUS_SUCCESS;
        break;

    default: status = STATUS_INVALID_DEVICE_REQUEST; break;
    }
    WdfRequestCompleteWithInformation(Request, status, NT_SUCCESS(status) ? information : 0);
}
