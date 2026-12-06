package com.openvsp.nativeio;

/** Keep these values identical to driver/openvsp_ioctl.h. */
public final class BridgeIoctl {
    private BridgeIoctl() {
    }

    private static final int FILE_DEVICE_UNKNOWN = 0x22;
    private static final int METHOD_BUFFERED = 0;
    private static final int FILE_READ_DATA = 0x0001;
    private static final int FILE_WRITE_DATA = 0x0002;

    private static int ctlCode(int function, int access) {
        return (FILE_DEVICE_UNKNOWN << 16) | (access << 14) | (function << 2) | METHOD_BUFFERED;
    }

    // Data-path IOCTLs. Each request carries an explicit PortId
    // (OPENVSP_PORT_SELECT
    // or OPENVSP_PORT_WRITE header) so a single control device can serve all ports.
    public static final int IOCTL_OPENVSP_SERVICE_READ = ctlCode(0x800, FILE_READ_DATA);
    public static final int IOCTL_OPENVSP_SERVICE_WRITE = ctlCode(0x801, FILE_WRITE_DATA);
    public static final int IOCTL_OPENVSP_GET_VERSION = ctlCode(0x802, FILE_READ_DATA);
    public static final int IOCTL_OPENVSP_SERVICE_READ_POLL = ctlCode(0x803, FILE_READ_DATA);

    // Management IOCTLs handled by the same control device.
    public static final int IOCTL_OPENVSP_CREATE_PORT = ctlCode(0x810, FILE_READ_DATA | FILE_WRITE_DATA);
    public static final int IOCTL_OPENVSP_REMOVE_PORT = ctlCode(0x811, FILE_WRITE_DATA);
    public static final int IOCTL_OPENVSP_ENUM_PORTS = ctlCode(0x812, FILE_READ_DATA);
    public static final int IOCTL_OPENVSP_GET_PORT_CONFIG = ctlCode(0x813, FILE_READ_DATA);
    public static final int IOCTL_OPENVSP_SET_PORT_CONFIG = ctlCode(0x814, FILE_WRITE_DATA);

    public static final int OPENVSP_MAX_TRANSFER = 65536;
    public static final int OPENVSP_MAX_PORTS = 256;

    /** Mirrors driver OPENVSP_PROTOCOL_VERSION. v2 adds ComName + serial config. */
    public static final int OPENVSP_PROTOCOL_VERSION = 2;
}
