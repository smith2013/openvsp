package com.openvsp.bridge;

import com.openvsp.config.AppConfig;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.LinkedBlockingDeque;
import java.util.concurrent.atomic.AtomicBoolean;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Bridges one serial endpoint (virtual or physical COM) to one TCP endpoint.
 * Type-agnostic: the serial side is supplied as a {@link Transport}. All
 * bidirectional bytes pass through here, which is where {@link TrafficLog}
 * records happen.
 */
public final class TcpBridge implements AutoCloseable {
    private static final Logger log = LoggerFactory.getLogger(TcpBridge.class);
    private static final int READ_BUFFER = 4096;
    private static final int WRITE_BUFFER = 4096;

    private final String id;
    private final Transport transport;
    private final AppConfig.Tcp tcp;
    private final TrafficLog traffic;
    private final AtomicBoolean running = new AtomicBoolean(true);
    private final ExecutorService workers = Executors.newVirtualThreadPerTaskExecutor();
    /*
     * In-memory retry buffer survives TCP session reconnects within this process.
     */
    private final LinkedBlockingDeque<byte[]> pendingToTcp = new LinkedBlockingDeque<>(256);
    private volatile Socket activeSocket;
    private volatile ServerSocket server;
    private volatile String tcpState = "idle";

    public TcpBridge(String id, Transport transport, AppConfig.Tcp tcp, TrafficLog traffic) {
        this.id = id;
        this.transport = transport;
        this.tcp = tcp;
        this.traffic = traffic;
    }

    public String tcpState() {
        return tcpState;
    }

    public void run() throws Exception {
        String mode = tcp.mode() == null ? "SERVER" : tcp.mode().toUpperCase();
        if (mode.equals("SERVER"))
            runServer();
        else if (mode.equals("CLIENT"))
            runClient();
        else
            throw new IllegalArgumentException("tcp.mode must be CLIENT or SERVER");
    }

    private void runClient() throws InterruptedException {
        while (running.get()) {
            tcpState = "reconnecting";
            try (Socket socket = new Socket()) {
                socket.connect(new InetSocketAddress(tcp.host(), tcp.port()), tcp.connectTimeoutMillis());
                socket.setSendBufferSize(tcp.socketBufferBytes());
                socket.setReceiveBufferSize(tcp.socketBufferBytes());
                activeSocket = socket;
                tcpState = "connected";
                log.info("{} TCP connected to {}:{}", id, tcp.host(), tcp.port());
                bridgeSession(socket);
            } catch (Exception e) {
                if (running.get())
                    log.warn("{} TCP session ended: {}. Reconnect in {} ms", id, e.toString(),
                            tcp.reconnectMillis());
            } finally {
                activeSocket = null;
                tcpState = "reconnecting";
            }
            Thread.sleep(tcp.reconnectMillis());
        }
        tcpState = "idle";
    }

    private void runServer() throws IOException {
        server = new ServerSocket();
        server.bind(new InetSocketAddress(tcp.port()));
        tcpState = "listening";
        log.info("{} TCP server listening on {}", id, tcp.port());
        while (running.get()) {
            try (Socket socket = server.accept()) {
                activeSocket = socket;
                tcpState = "connected";
                log.info("{} TCP client connected: {}", id, socket.getRemoteSocketAddress());
                try {
                    bridgeSession(socket);
                } catch (Exception e) {
                    log.warn("{} TCP client session ended: {}", id, e.toString());
                } finally {
                    activeSocket = null;
                    tcpState = "listening";
                }
            }
        }
        tcpState = "idle";
    }

    private void bridgeSession(Socket socket) throws Exception {
        socket.setTcpNoDelay(true);
        AtomicBoolean session = new AtomicBoolean(true);
        var out = socket.getOutputStream();
        var in = socket.getInputStream();
        var toTcp = workers.submit(() -> {
            try {
                while (running.get() && session.get() && !socket.isClosed()) {
                    byte[] pending = pendingToTcp.peekFirst();
                    if (pending != null) {
                        /*
                         * Keep the head item until write+flush succeeds. On
                         * IOException it remains queued and is retried after the
                         * next TCP connection.
                         */
                        out.write(pending);
                        out.flush();
                        pendingToTcp.removeFirstOccurrence(pending);
                        continue;
                    }
                    byte[] data = transport.read(READ_BUFFER);
                    if (data.length > 0) {
                        traffic.record(TrafficLog.COM_TO_TCP, data, 0, data.length);
                        if (!pendingToTcp.offerLast(data))
                            throw new IOException("TCP retry queue is full; COM receive is back-pressured");
                    } else {
                        Thread.sleep(2); // Polling read: avoid a busy loop when COM is idle.
                    }
                }
            } catch (Exception e) {
                if (session.get())
                    log.debug("{} COM-to-TCP worker stopped; queued bytes retained: {}", id, e.toString());
            } finally {
                session.set(false);
                try {
                    socket.close();
                } catch (IOException ignored) {
                }
            }
        });
        try {
            byte[] buffer = new byte[WRITE_BUFFER];
            int n;
            while (running.get() && session.get() && (n = in.read(buffer)) >= 0) {
                if (n > 0) {
                    traffic.record(TrafficLog.TCP_TO_COM, buffer, 0, n);
                    transport.write(buffer, 0, n);
                }
            }
        } finally {
            session.set(false);
            try {
                socket.close();
            } catch (IOException ignored) {
            }
            toTcp.cancel(true);
        }
    }

    /**
     * Injects data from the management UI without disturbing the TCP session.
     * COM_TO_TCP -> queued for the next/current TCP peer; TCP_TO_COM -> written
     * directly to the serial endpoint.
     */
    public void inject(String direction, byte[] data) throws IOException {
        if (direction.equalsIgnoreCase(TrafficLog.COM_TO_TCP)) {
            traffic.record(TrafficLog.COM_TO_TCP, data, 0, data.length);
            if (!pendingToTcp.offerLast(data))
                throw new IOException("TCP retry queue is full");
            return;
        }
        if (direction.equalsIgnoreCase(TrafficLog.TCP_TO_COM)) {
            traffic.record(TrafficLog.TCP_TO_COM, data, 0, data.length);
            transport.write(data, 0, data.length);
            return;
        }
        throw new IllegalArgumentException("direction은 COM_TO_TCP 또는 TCP_TO_COM이어야 합니다");
    }

    @Override
    public void close() {
        running.set(false);
        try {
            if (activeSocket != null)
                activeSocket.close();
        } catch (IOException ignored) {
        }
        try {
            if (server != null)
                server.close();
        } catch (IOException ignored) {
        }
        workers.shutdownNow();
        transport.close();
    }
}
