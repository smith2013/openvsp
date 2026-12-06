#!/usr/bin/env python3
from pathlib import Path

root = Path(__file__).resolve().parents[1]
serial = (root / "driver/openvsp_serial_ioctl.c").read_text(encoding="utf-8")
control = (root / "driver/openvsp_control.c").read_text(encoding="utf-8")
datapath = (root / "driver/openvsp_datapath.c").read_text(encoding="utf-8")

checks = {
    "PURGE IOCTL": "case IOCTL_SERIAL_PURGE:" in serial,
    "RX abort queue drain": "SERIAL_PURGE_RXABORT" in serial and "STATUS_CANCELLED" in serial,
    "RX ring clear": "driverCtx->ServiceToApp.Count = 0;" in serial,
    "TX ring clear": "driverCtx->AppToService.Count = 0;" in serial,
    "GET_COMMSTATUS": "case IOCTL_SERIAL_GET_COMMSTATUS:" in serial,
    "report-and-clear errors": "ctx->SerialErrors = 0;" in serial,
    "GET_PROPERTIES": "case IOCTL_SERIAL_GET_PROPERTIES:" in serial,
    "no modem capabilities advertised": "properties.ProvCapabilities = 0;" in serial,
    "receive overrun recorded": "SERIAL_ERROR_QUEUEOVERRUN" in control,
    "read request accumulates requested length": "ReadCtx->BytesRead >= ReadCtx->RequestedLength" in datapath,
    "inter-byte timeout restarts on received data": "ReadCtx->LastByteTime100ns = OpenVspNow100ns();" in datapath,
    "total read timeout uses multiplier and constant": "ReadTotalTimeoutMultiplier" in datapath and "ReadTotalTimeoutConstant" in datapath,
    "timeout completes with partial byte count": "STATUS_TIMEOUT, readCtx->BytesRead" in datapath,
    "read cancellation callback configured": "EvtIoCanceledOnQueue = OpenVspEvtComReadCanceled" in datapath,
    "timer expiry requeues if deadline not reached": "WdfRequestRequeue(retrieved)" in datapath,
    "immediate special mode waits when empty and constant is set": "readCtx->BytesRead != 0 || readCtx->TotalTimeout100ns == 0" in datapath,
    "pending COM Write queue exists": "PendingComWriteQueue" in datapath and "PendingComWriteQueue" in (root / "driver/openvsp_driver.h").read_text(encoding="utf-8"),
    "ring-full Write remains pending": "wait for the service to drain AppToService" in datapath,
    "write total timeout multiplier and constant": "WriteTotalTimeoutMultiplier" in datapath and "WriteTotalTimeoutConstant" in datapath,
    "write timeout callback": "OpenVspEvtWriteTimeout" in datapath,
    "write cancellation callback": "OpenVspEvtComWriteCanceled" in datapath,
    "TXABORT cancels queued writes": "SERIAL_PURGE_TXABORT" in serial and "pendingWrite" in serial,
    "service drain wakes pending writes": "OpenVspDrainComWrites(ctx);" in control,
    "oversized atomic Write rejected": "STATUS_INVALID_BUFFER_SIZE" in datapath,
}
failed = [name for name, ok in checks.items() if not ok]
for name, ok in checks.items():
    print(("PASS" if ok else "FAIL") + "  " + name)
if failed:
    raise SystemExit("Static contract checks failed: " + ", ".join(failed))
print(f"All {len(checks)} static contract checks passed.")
