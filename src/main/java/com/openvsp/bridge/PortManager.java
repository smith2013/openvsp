package com.openvsp.bridge;

import com.fazecast.jSerialComm.SerialPort;
import com.openvsp.config.AppConfig;
import com.openvsp.nativeio.Kernel32Bridge;
import com.openvsp.nativeio.Kernel32Bridge.PortInfo;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Objects;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Owns the live port set (virtual OpenVSP + physical COM) and their TCP
 * bridges. This class is the source of truth for the runtime configuration;
 * config/openvsp.json is its persistent copy.
 */
public final class PortManager implements AutoCloseable {
    private static final Logger log = LoggerFactory.getLogger(PortManager.class);

    /** REST/serialization view: one row of the management table. */
    public record PortView(String id, String type, Integer portId, String comName, boolean bound, String state,
            AppConfig.Serial serial, AppConfig.Tcp tcp, long comToTcpBytes, long tcpToComBytes) {
    }

    private final AppConfig.Driver driver;
    private final Kernel32Bridge device;
    private final Path configPath;
    private final Object lock = new Object();
    private final Map<String, RuntimePort> ports = new LinkedHashMap<>();

    private record RuntimePort(String id, AppConfig.PortSpec spec, Integer portId, Transport transport,
            TcpBridge bridge, Thread thread, TrafficLog traffic) {
    }

    public PortManager(AppConfig.Driver driver, Kernel32Bridge device, Path configPath) {
        this.driver = driver;
        this.device = device;
        this.configPath = configPath;
    }

    public void startFromConfig(List<AppConfig.PortSpec> specs) throws IOException {
        List<AppConfig.PortSpec> normalized = new ArrayList<>();
        if (specs != null)
            for (AppConfig.PortSpec spec : specs)
                if (spec != null)
                    normalized.add(spec.normalized());
        reconcile(normalized);
    }

    /** Creates one port (virtual or physical) and starts its TCP bridge. */
    public PortView create(AppConfig.PortSpec spec) throws IOException {
        AppConfig.PortSpec s = spec.normalized();
        String id = s.id();
        synchronized (lock) {
            if (ports.containsKey(id))
                throw new IOException("이미 존재하는 포트입니다: " + id);
        }

        Transport transport;
        Integer portId = null;
        String comName = null;
        if (s.type().equals("VIRTUAL")) {
            portId = device.createPort();
            device.setPortConfig(portId, s.serial().baudRate(), s.serial().dataBits(),
                    s.serial().stopBits(), s.serial().parity());
            transport = new VirtualComTransport(device, portId);
            log.info("가상 COM 포트 생성: {} ({})", id, portId);
        } else {
            comName = s.comName();
            transport = RealComTransport.open(comName, s.serial());
            log.info("실물 COM 포트 열기: {}", comName);
        }

        TrafficLog traffic = new TrafficLog();
        TcpBridge bridge = new TcpBridge(id, transport, s.tcp(), traffic);
        Thread thread = Thread.ofVirtual().name("bridge-" + id).start(() -> {
            try {
                bridge.run();
            } catch (Exception e) {
                log.error("포트 {} 브리지 종료: {}", id, e.toString());
            }
        });

        RuntimePort rt = new RuntimePort(id, s, portId, transport, bridge, thread, traffic);
        synchronized (lock) {
            ports.put(id, rt);
        }
        return view(rt, isBound(portId));
    }

    /** Stops a port's bridge and releases its COM (driver PDO or physical). */
    public void remove(String id) throws IOException {
        RuntimePort rt;
        synchronized (lock) {
            rt = ports.remove(id);
        }
        if (rt == null)
            throw new IOException("포트를 찾을 수 없습니다: " + id);
        stopRuntime(rt);
        if (rt.portId() != null)
            device.removePort(rt.portId());
        log.info("포트 제거: {}", id);
    }

    public List<PortView> list() throws IOException {
        Map<Integer, PortInfo> driverPorts = new LinkedHashMap<>();
        try {
            for (PortInfo info : device.enumPorts())
                driverPorts.put(info.portId(), info);
        } catch (IOException e) {
            log.warn("드라이버 포트 열거 실패: {}", e.toString());
        }

        List<PortView> views = new ArrayList<>();
        List<RuntimePort> snapshot;
        synchronized (lock) {
            snapshot = new ArrayList<>(ports.values());
        }
        for (RuntimePort rt : snapshot)
            views.add(view(rt, rt.portId() != null && driverPorts.containsKey(rt.portId())
                    && driverPorts.get(rt.portId()).bound()));
        return views;
    }

    public PortView get(String id) throws IOException {
        RuntimePort rt;
        synchronized (lock) {
            rt = ports.get(id);
        }
        if (rt == null)
            throw new IOException("포트를 찾을 수 없습니다: " + id);
        return view(rt, isBound(rt.portId()));
    }

    public TrafficLog traffic(String id) throws IOException {
        synchronized (lock) {
            RuntimePort rt = ports.get(id);
            if (rt == null)
                throw new IOException("포트를 찾을 수 없습니다: " + id);
            return rt.traffic();
        }
    }

    public void inject(String id, String direction, byte[] data) throws IOException {
        RuntimePort rt;
        synchronized (lock) {
            rt = ports.get(id);
        }
        if (rt == null)
            throw new IOException("포트를 찾을 수 없습니다: " + id);
        rt.bridge().inject(direction, data);
    }

    /** Lists currently available physical COM ports (jSerialComm). */
    public List<String> comPorts() {
        List<String> names = new ArrayList<>();
        for (SerialPort port : SerialPort.getCommPorts())
            names.add(port.getSystemPortName());
        return names;
    }

    /** Replaces an existing port's spec (remove + recreate when changed). */
    public PortView update(String id, AppConfig.PortSpec spec) throws IOException {
        AppConfig.PortSpec s = spec.normalized();
        RuntimePort existing;
        synchronized (lock) {
            existing = ports.get(id);
        }
        if (existing == null)
            return create(s);
        if (sameSpec(existing.spec(), s))
            return view(existing, isBound(existing.portId()));
        remove(id);
        return create(s);
    }

    public int protocolVersion() {
        return device.getProtocolVersion();
    }

    public AppConfig loadConfig() throws IOException {
        try {
            return AppConfig.load(configPath);
        } catch (IOException e) {
            throw e;
        } catch (Exception e) {
            throw new IOException("설정 파일을 읽을 수 없습니다: " + configPath, e);
        }
    }

    /** Persists the supplied config atomically and reconciles the live set. */
    public synchronized List<PortView> saveConfig(AppConfig config) throws IOException {
        List<AppConfig.PortSpec> normalized = new ArrayList<>();
        if (config.ports() != null)
            for (AppConfig.PortSpec spec : config.ports())
                if (spec != null)
                    normalized.add(spec.normalized());

        Path dir = configPath.toAbsolutePath().getParent();
        if (dir != null)
            Files.createDirectories(dir);
        Path tmp = configPath.resolveSibling(configPath.getFileName() + ".tmp");
        byte[] json = AppConfig.mapper().writerWithDefaultPrettyPrinter()
                .writeValueAsBytes(new AppConfig(config.driver(), config.http(), normalized));
        Files.write(tmp, json);

        Path bak = configPath.resolveSibling(configPath.getFileName() + ".bak");
        if (Files.exists(configPath))
            try {
                Files.copy(configPath, bak, StandardCopyOption.REPLACE_EXISTING);
            } catch (IOException ignored) {
                log.warn("설정 백업 실패: {}", bak);
            }
        try {
            Files.move(tmp, configPath, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        } catch (IOException atomicNotSupported) {
            Files.move(tmp, configPath, StandardCopyOption.REPLACE_EXISTING);
        }
        return reconcile(normalized);
    }

    /** Creates/updates/removes ports so the live set matches the desired specs. */
    private List<PortView> reconcile(List<AppConfig.PortSpec> desired) throws IOException {
        Map<String, AppConfig.PortSpec> wanted = new LinkedHashMap<>();
        for (AppConfig.PortSpec spec : desired)
            wanted.put(spec.id(), spec);

        List<RuntimePort> current;
        synchronized (lock) {
            current = new ArrayList<>(ports.values());
        }
        // Remove ports no longer desired.
        for (RuntimePort rt : current) {
            if (!wanted.containsKey(rt.id())) {
                remove(rt.id());
            }
        }
        // Create or replace changed ports.
        List<PortView> views = new ArrayList<>();
        for (AppConfig.PortSpec spec : wanted.values()) {
            RuntimePort existing;
            synchronized (lock) {
                existing = ports.get(spec.id());
            }
            if (existing == null || !sameSpec(existing.spec(), spec)) {
                if (existing != null)
                    remove(existing.id());
                views.add(create(spec));
            } else {
                views.add(view(existing, isBound(existing.portId())));
            }
        }
        return views;
    }

    private static boolean sameSpec(AppConfig.PortSpec a, AppConfig.PortSpec b) {
        return Objects.equals(a.type(), b.type())
                && Objects.equals(a.comName(), b.comName())
                && Objects.equals(a.serial(), b.serial())
                && Objects.equals(a.tcp(), b.tcp());
    }

    private PortView view(RuntimePort rt, boolean bound) {
        return new PortView(rt.id(), rt.spec().type(), rt.portId(),
                rt.spec().type().equals("REAL") ? rt.spec().comName() : resolveVirtualComName(rt.portId()),
                bound, rt.bridge().tcpState(), rt.spec().serial(), rt.spec().tcp(),
                rt.traffic().comToTcpBytes(), rt.traffic().tcpToComBytes());
    }

    private String resolveVirtualComName(Integer portId) {
        if (portId == null)
            return null;
        try {
            for (PortInfo info : device.enumPorts())
                if (info.portId() == portId)
                    return info.comName();
        } catch (IOException ignored) {
        }
        return null;
    }

    private boolean isBound(Integer portId) throws IOException {
        if (portId == null)
            return false;
        for (PortInfo info : device.enumPorts())
            if (info.portId() == portId)
                return info.bound();
        return false;
    }

    private void stopRuntime(RuntimePort rt) {
        rt.bridge().close();
        rt.thread().interrupt();
    }

    @Override
    public void close() {
        List<RuntimePort> snapshot;
        synchronized (lock) {
            snapshot = new ArrayList<>(ports.values());
            ports.clear();
        }
        for (RuntimePort rt : snapshot)
            stopRuntime(rt);
    }
}
