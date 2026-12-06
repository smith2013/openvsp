package com.openvsp.config;

import com.fasterxml.jackson.databind.DeserializationFeature;
import com.fasterxml.jackson.databind.ObjectMapper;
import java.nio.file.Path;
import java.util.List;
import java.util.Locale;
import java.util.UUID;

/**
 * Root configuration model. Deserialized from config/openvsp.json. A port is
 * either VIRTUAL (OpenVSP bus PDO, the driver assigns the integer PortId) or
 * REAL (a physical COM port opened through jSerialComm).
 */
public record AppConfig(Driver driver, Http http, List<PortSpec> ports) {
    public record Driver(String devicePath, int ioctlReadBufferBytes, int ioctlWriteChunkBytes) {
    }

    public record Http(int port) {
    }

    public record PortSpec(String id, String type, String comName, Serial serial, Tcp tcp) {
        /**
         * Fills defaults and canonicalizes the type/parity/flow-control strings.
         * Stable identity: REAL ports are keyed by "com:" + COM name; VIRTUAL
         * ports keep their id (auto-generated when absent).
         */
        public PortSpec normalized() {
            String t = type == null || type.isBlank() ? "VIRTUAL" : type.trim().toUpperCase(Locale.ROOT);
            if (!t.equals("VIRTUAL") && !t.equals("REAL"))
                throw new IllegalArgumentException("type은 VIRTUAL 또는 REAL이어야 합니다: " + type);
            Serial s = serial == null ? Serial.DEFAULT : serial.normalized();
            String cid = id;
            if (cid == null || cid.isBlank()) {
                if (t.equals("REAL"))
                    cid = "com:" + (comName == null ? "" : comName.trim().toUpperCase(Locale.ROOT));
                else
                    cid = "vport:" + UUID.randomUUID();
            }
            String cn = t.equals("REAL") ? (comName == null ? null : comName.trim().toUpperCase(Locale.ROOT)) : null;
            return new PortSpec(cid, t, cn, s, tcp);
        }
    }

    public record Serial(int baudRate, int dataBits, int stopBits, String parity, String flowControl) {
        public static final Serial DEFAULT = new Serial(9600, 8, 1, "NONE", "NONE");

        public Serial normalized() {
            int b = baudRate <= 0 ? 9600 : baudRate;
            int d = dataBits < 5 || dataBits > 8 ? 8 : dataBits;
            int s = stopBits == 2 ? 2 : 1;
            String p = parity == null || parity.isBlank() ? "NONE" : parity.trim().toUpperCase(Locale.ROOT);
            String f = flowControl == null || flowControl.isBlank() ? "NONE"
                    : flowControl.trim().toUpperCase(Locale.ROOT);
            return new Serial(b, d, s, p, f);
        }
    }

    public record Tcp(String mode, String host, int port, int connectTimeoutMillis,
            int reconnectMillis, int socketBufferBytes) {
    }

    public static AppConfig load(Path path) throws Exception {
        return mapper().readValue(path.toFile(), AppConfig.class);
    }

    public static ObjectMapper mapper() {
        ObjectMapper m = new ObjectMapper();
        m.configure(DeserializationFeature.FAIL_ON_UNKNOWN_PROPERTIES, false);
        return m;
    }
}
