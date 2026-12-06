package com.openvsp.bridge;

import com.openvsp.nativeio.Kernel32Bridge;
import java.io.IOException;

/**
 * Transport over an OpenVSP virtual COM port (driver IOCTL + integer PortId).
 */
public final class VirtualComTransport implements Transport {
    private final Kernel32Bridge device;
    private final int portId;

    public VirtualComTransport(Kernel32Bridge device, int portId) {
        this.device = device;
        this.portId = portId;
    }

    @Override
    public byte[] read(int maxBytes) throws IOException {
        return device.readFromCom(portId, maxBytes);
    }

    @Override
    public void write(byte[] data, int off, int len) throws IOException {
        device.writeToCom(portId, data, off, len);
    }

    @Override
    public String name() {
        return "vport:" + portId;
    }

    @Override
    public void close() {
        // The PortManager owns the driver PortId lifecycle; nothing to release here.
    }
}
