package com.openvsp.bridge;

import com.fazecast.jSerialComm.SerialPort;
import com.openvsp.config.AppConfig;
import com.openvsp.config.SerialParams;
import java.io.IOException;

/** Transport over a physical COM port, opened exclusively via jSerialComm. */
public final class RealComTransport implements Transport {
    private final SerialPort port;
    private final Object writeLock = new Object();

    private RealComTransport(SerialPort port) {
        this.port = port;
    }

    /** Opens the port and applies the requested serial parameters. */
    public static RealComTransport open(String comName, AppConfig.Serial serial) throws IOException {
        SerialPort port = SerialPort.getCommPort(comName);
        if (port == null)
            throw new IOException("COM 포트를 찾을 수 없습니다: " + comName);
        if (!port.openPort())
            throw new IOException("COM 포트를 열 수 없습니다(사용 중/부재): " + comName);
        try {
            port.setComPortParameters(serial.baudRate(), serial.dataBits(),
                    SerialParams.jSerialStopBits(serial.stopBits()), SerialParams.jSerialParity(serial.parity()));
            port.setFlowControl(SerialParams.jSerialFlowControl(serial.flowControl()));
        } catch (Exception e) {
            port.closePort();
            throw new IOException("COM 포트 파라미터 적용 실패: " + comName, e);
        }
        return new RealComTransport(port);
    }

    @Override
    public byte[] read(int maxBytes) throws IOException {
        int available = port.bytesAvailable();
        if (available <= 0)
            return new byte[0];
        int n = Math.min(available, maxBytes);
        byte[] buffer = new byte[n];
        int read = port.readBytes(buffer, n);
        if (read <= 0)
            return new byte[0];
        if (read == n)
            return buffer;
        byte[] trimmed = new byte[read];
        System.arraycopy(buffer, 0, trimmed, 0, read);
        return trimmed;
    }

    @Override
    public void write(byte[] data, int off, int len) throws IOException {
        synchronized (writeLock) {
            int written = port.writeBytes(data, len, off);
            if (written != len)
                throw new IOException("실물 COM 쓰기 불완전: " + written + "/" + len);
        }
    }

    @Override
    public String name() {
        return port.getSystemPortName();
    }

    @Override
    public void close() {
        port.closePort();
    }
}
