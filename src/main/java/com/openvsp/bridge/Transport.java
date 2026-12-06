package com.openvsp.bridge;

import java.io.IOException;

/**
 * Serial-side abstraction used by {@link TcpBridge}. Implementations hide the
 * difference between a virtual OpenVSP COM port (driver IOCTL) and a physical
 * COM port (jSerialComm), so the TCP bridging logic is type-agnostic.
 */
public interface Transport extends AutoCloseable {
    /** Non-blocking read of up to maxBytes currently available. */
    byte[] read(int maxBytes) throws IOException;

    void write(byte[] data, int off, int len) throws IOException;

    /** Display/log name, e.g. "COM3" or "vport:1". */
    String name();

    @Override
    void close();
}
