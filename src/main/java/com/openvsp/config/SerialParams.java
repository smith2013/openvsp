package com.openvsp.config;

import com.fazecast.jSerialComm.SerialPort;
import java.util.Locale;

/**
 * Translates the config's serial vocabulary (NONE/ODD/EVEN/MARK/SPACE,
 * RTS_CTS/XON_XOFF, stopBits 1/2) into jSerialComm constants (real COM) and the
 * driver's ntddser codes (virtual COM, protocol v2 SET_PORT_CONFIG).
 */
public final class SerialParams {
    private SerialParams() {
    }

    public static int jSerialParity(String parity) {
        return switch (norm(parity)) {
            case "ODD" -> SerialPort.ODD_PARITY;
            case "EVEN" -> SerialPort.EVEN_PARITY;
            case "MARK" -> SerialPort.MARK_PARITY;
            case "SPACE" -> SerialPort.SPACE_PARITY;
            default -> SerialPort.NO_PARITY;
        };
    }

    public static int jSerialStopBits(int stopBits) {
        return stopBits == 2 ? SerialPort.TWO_STOP_BITS : SerialPort.ONE_STOP_BIT;
    }

    public static int jSerialFlowControl(String flowControl) {
        return switch (norm(flowControl)) {
            case "RTS_CTS" -> SerialPort.FLOW_CONTROL_RTS_ENABLED | SerialPort.FLOW_CONTROL_CTS_ENABLED;
            case "XON_XOFF" -> SerialPort.FLOW_CONTROL_XONXOFF_IN_ENABLED | SerialPort.FLOW_CONTROL_XONXOFF_OUT_ENABLED;
            default -> SerialPort.FLOW_CONTROL_DISABLED;
        };
    }

    /** ntddser SERIAL_LINE_CONTROL.StopBits: STOP_BIT_1=0, STOP_BITS_2=2. */
    public static int driverStopBits(int stopBits) {
        return stopBits == 2 ? 2 : 0;
    }

    /**
     * ntddser SERIAL_LINE_CONTROL.Parity: NO_PARITY=0, ODD=1, EVEN=2, MARK=3,
     * SPACE=4.
     */
    public static int driverParity(String parity) {
        return switch (norm(parity)) {
            case "ODD" -> 1;
            case "EVEN" -> 2;
            case "MARK" -> 3;
            case "SPACE" -> 4;
            default -> 0;
        };
    }

    private static String norm(String s) {
        return s == null ? "NONE" : s.trim().toUpperCase(Locale.ROOT);
    }
}
