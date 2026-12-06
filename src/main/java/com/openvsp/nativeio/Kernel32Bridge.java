package com.openvsp.nativeio;

import com.openvsp.config.SerialParams;
import com.sun.jna.Memory;
import com.sun.jna.Native;
import com.sun.jna.Pointer;
import com.sun.jna.platform.win32.Kernel32;
import com.sun.jna.platform.win32.WinBase;
import com.sun.jna.platform.win32.WinNT;
import com.sun.jna.ptr.IntByReference;
import java.io.Closeable;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.locks.LockSupport;
import java.util.concurrent.TimeUnit;

/**
 * Synchronous private-IOCTL client for the single OpenVSP control device. The
 * same device handles port management (create/remove/enumerate) and the
 * port-scoped data path; every data call carries an explicit PortId.
 *
 * <p>
 * Protocol v2 adds the per-port COM name ({@code ENUM_PORT_ENTRY.ComName})
 * and serial configuration ({@code SET_PORT_CONFIG}/{@code GET_PORT_CONFIG}).
 * This client auto-detects the protocol version and degrades gracefully on v1.
 */
public final class Kernel32Bridge implements Closeable {
    private final WinNT.HANDLE readHandle;
    private final WinNT.HANDLE writeHandle;
    private final int protocolVersion;

    public record PortInfo(int portId, boolean bound, String comName) {
    }

    public Kernel32Bridge(String devicePath) throws IOException {
        if (!isWindows())
            throw new IOException("OpenVSP native driver backend is Windows-only");
        readHandle = openDevice(devicePath);
        if (WinBase.INVALID_HANDLE_VALUE.equals(readHandle))
            throw new IOException("Cannot open OpenVSP read channel. Win32 error=" + Native.getLastError());
        writeHandle = openDevice(devicePath);
        if (WinBase.INVALID_HANDLE_VALUE.equals(writeHandle)) {
            int error = Native.getLastError();
            Kernel32.INSTANCE.CloseHandle(readHandle);
            throw new IOException("Cannot open OpenVSP write channel. Win32 error=" + error);
        }
        int version = 1;
        try {
            version = getVersion();
        } catch (IOException ignored) {
            // Older driver without GET_VERSION; keep protocol v1 behavior.
        }
        protocolVersion = version;
    }

    private static WinNT.HANDLE openDevice(String devicePath) {
        return Kernel32.INSTANCE.CreateFile(devicePath,
                WinNT.GENERIC_READ | WinNT.GENERIC_WRITE,
                WinNT.FILE_SHARE_READ | WinNT.FILE_SHARE_WRITE,
                null, WinNT.OPEN_EXISTING, WinNT.FILE_ATTRIBUTE_NORMAL, null);
    }

    private static boolean isWindows() {
        return System.getProperty("os.name", "").toLowerCase().contains("win");
    }

    private static int ioctl(WinNT.HANDLE handle, int code, Pointer in, int inLen,
            Pointer out, int outLen, IntByReference returned) throws IOException {
        boolean ok = Kernel32.INSTANCE.DeviceIoControl(handle, code, in, inLen, out, outLen, returned, null);
        if (!ok)
            throw new IOException(
                    "IOCTL 0x" + Integer.toHexString(code) + " failed. Win32 error=" + Native.getLastError());
        return returned.getValue();
    }

    public int getProtocolVersion() {
        return protocolVersion;
    }

    /** Poll the service-readable ring for one port (non-blocking read). */
    public byte[] readFromCom(int portId, int maxBytes) throws IOException {
        Memory in = new Memory(Integer.BYTES);
        in.setInt(0, portId);
        Memory out = new Memory(maxBytes);
        IntByReference returned = new IntByReference();
        ioctl(readHandle, BridgeIoctl.IOCTL_OPENVSP_SERVICE_READ_POLL,
                in, (int) in.size(), out, maxBytes, returned);
        int n = returned.getValue();
        if (n <= 0)
            return new byte[0];
        return out.getByteArray(0, n);
    }

    /** Injects network bytes into one port's COM receive queue. */
    public void writeToCom(int portId, byte[] bytes, int offset, int length) throws IOException {
        if (length == 0)
            return;
        int sent = 0;
        while (sent < length) {
            int chunk = Math.min(length - sent, BridgeIoctl.OPENVSP_MAX_TRANSFER);
            // OPENVSP_PORT_WRITE = ULONG PortId + ULONG Length, then inline payload.
            Memory in = new Memory(Integer.BYTES * 2L + chunk);
            in.setInt(0, portId);
            in.setInt(Integer.BYTES, chunk);
            in.write(Integer.BYTES * 2L, bytes, offset + sent, chunk);
            Memory out = new Memory(Integer.BYTES);
            IntByReference returned = new IntByReference();
            boolean ok = Kernel32.INSTANCE.DeviceIoControl(writeHandle,
                    BridgeIoctl.IOCTL_OPENVSP_SERVICE_WRITE, in, (int) in.size(), out, Integer.BYTES, returned, null);
            if (!ok) {
                int error = Native.getLastError();
                if (error == 170) { // ERROR_BUSY: bounded driver ring is full; apply backpressure.
                    if (Thread.currentThread().isInterrupted())
                        throw new IOException("Interrupted by caller");
                    LockSupport.parkNanos(TimeUnit.MILLISECONDS.toNanos(2));
                    continue;
                }
                throw new IOException("SERVICE_WRITE IOCTL failed. Win32 error=" + error);
            }
            if (returned.getValue() != Integer.BYTES)
                throw new IOException("SERVICE_WRITE returned an invalid response length: " + returned.getValue());
            int accepted = out.getInt(0);
            if (accepted <= 0 || accepted > chunk)
                throw new IOException("SERVICE_WRITE returned invalid byte count: " + accepted);
            sent += accepted;
            if (accepted < chunk) {
                if (Thread.currentThread().isInterrupted())
                    throw new IOException("Interrupted while waiting for driver receive-buffer space");
                LockSupport.parkNanos(TimeUnit.MILLISECONDS.toNanos(2));
            }
        }
    }

    /** Ask the bus driver to create a new dynamic virtual COM port. */
    public int createPort() throws IOException {
        Memory out = new Memory(Integer.BYTES);
        IntByReference returned = new IntByReference();
        ioctl(writeHandle, BridgeIoctl.IOCTL_OPENVSP_CREATE_PORT, null, 0, out, Integer.BYTES, returned);
        if (returned.getValue() != Integer.BYTES)
            throw new IOException("CREATE_PORT returned an invalid response length: " + returned.getValue());
        return out.getInt(0);
    }

    public void removePort(int portId) throws IOException {
        Memory in = new Memory(Integer.BYTES);
        in.setInt(0, portId);
        IntByReference returned = new IntByReference();
        ioctl(writeHandle, BridgeIoctl.IOCTL_OPENVSP_REMOVE_PORT, in, (int) in.size(), null, 0, returned);
    }

    public List<PortInfo> enumPorts() throws IOException {
        int entrySize = protocolVersion >= 2 ? 40 : Integer.BYTES * 2;
        int outSize = Integer.BYTES + BridgeIoctl.OPENVSP_MAX_PORTS * entrySize;
        Memory out = new Memory(outSize);
        IntByReference returned = new IntByReference();
        ioctl(readHandle, BridgeIoctl.IOCTL_OPENVSP_ENUM_PORTS, null, 0, out, outSize, returned);
        int count = out.getInt(0);
        int written = Math.min(count, (returned.getValue() - Integer.BYTES) / entrySize);
        List<PortInfo> result = new ArrayList<>(written);
        for (int i = 0; i < written; i++) {
            int base = Integer.BYTES + i * entrySize;
            int pid = out.getInt(base);
            int flags = out.getInt(base + Integer.BYTES);
            String comName = protocolVersion >= 2 ? readWideString(out, base + 8, 16) : null;
            result.add(new PortInfo(pid, (flags & 1) != 0, comName));
        }
        return result;
    }

    /** Sets the default serial configuration for a virtual port (protocol v2+). */
    public void setPortConfig(int portId, int baudRate, int dataBits, int stopBits, String parity)
            throws IOException {
        if (protocolVersion < 2)
            return;
        Memory in = new Memory(16);
        in.setInt(0, portId);
        in.setInt(4, 0); // Flags
        in.setInt(8, baudRate);
        in.setByte(12, (byte) SerialParams.driverStopBits(stopBits));
        in.setByte(13, (byte) SerialParams.driverParity(parity));
        in.setByte(14, (byte) dataBits);
        in.setByte(15, (byte) 0);
        IntByReference returned = new IntByReference();
        ioctl(writeHandle, BridgeIoctl.IOCTL_OPENVSP_SET_PORT_CONFIG, in, (int) in.size(), null, 0, returned);
    }

    public int getVersion() throws IOException {
        Memory out = new Memory(Integer.BYTES);
        IntByReference returned = new IntByReference();
        ioctl(readHandle, BridgeIoctl.IOCTL_OPENVSP_GET_VERSION, null, 0, out, Integer.BYTES, returned);
        return out.getInt(0);
    }

    private static String readWideString(Memory memory, long offset, int maxChars) {
        byte[] raw = memory.getByteArray(offset, maxChars * 2);
        int end = 0;
        while (end + 1 < raw.length && !(raw[end] == 0 && raw[end + 1] == 0))
            end += 2;
        if (end == 0)
            return null;
        String s = new String(raw, 0, end, StandardCharsets.UTF_16LE);
        return s.isBlank() ? null : s;
    }

    @Override
    public void close() {
        if (readHandle != null && !WinBase.INVALID_HANDLE_VALUE.equals(readHandle))
            Kernel32.INSTANCE.CloseHandle(readHandle);
        if (writeHandle != null && !WinBase.INVALID_HANDLE_VALUE.equals(writeHandle))
            Kernel32.INSTANCE.CloseHandle(writeHandle);
    }
}
