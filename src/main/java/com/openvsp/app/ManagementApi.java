package com.openvsp.app;

import com.fasterxml.jackson.databind.JsonNode;
import com.fasterxml.jackson.databind.ObjectMapper;
import com.openvsp.bridge.PortManager;
import com.openvsp.bridge.PortManager.PortView;
import com.openvsp.bridge.TrafficLog;
import com.openvsp.config.AppConfig;
import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Base64;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.Executors;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Embedded HTTP management UI + REST API (JDK built-in HttpServer). Serves the
 * Vue SPA from web/dist with SPA fallback, plus the full /api surface.
 */
public final class ManagementApi implements AutoCloseable {
    private static final Logger log = LoggerFactory.getLogger(ManagementApi.class);
    private static final ObjectMapper JSON = AppConfig.mapper();

    private final int port;
    private final PortManager ports;
    private final Path webRoot;
    private HttpServer server;

    public ManagementApi(AppConfig.Http http, PortManager ports, Path webRoot) {
        this.port = http.port();
        this.ports = ports;
        this.webRoot = webRoot;
    }

    public void start() throws IOException {
        server = HttpServer.create(new InetSocketAddress(port), 0);
        server.createContext("/api/", this::handleApi);
        server.createContext("/", this::handleStatic);
        server.setExecutor(Executors.newVirtualThreadPerTaskExecutor());
        server.start();
        log.info("관리 UI 실행 중: http://localhost:{}/", port);
    }

    @Override
    public void close() {
        if (server != null)
            server.stop(0);
    }

    // ------------------------------------------------------------------ API

    private void handleApi(HttpExchange ex) throws IOException {
        String method = ex.getRequestMethod();
        String path = ex.getRequestURI().getPath();
        try {
            switch (method + " " + path) {
                case "GET /api/ports" -> respondJson(ex, 200, ports.list());
                case "POST /api/ports" -> {
                    AppConfig.PortSpec spec = JSON.readValue(ex.getRequestBody(), AppConfig.PortSpec.class);
                    respondJson(ex, 201, ports.create(spec));
                }
                case "GET /api/com-ports" -> respondJson(ex, 200, ports.comPorts());
                case "GET /api/config" -> respondJson(ex, 200, ports.loadConfig());
                case "PUT /api/config" -> {
                    AppConfig config = JSON.readValue(ex.getRequestBody(), AppConfig.class);
                    respondJson(ex, 200, ports.saveConfig(config));
                }
                case "GET /api/status" -> respondJson(ex, 200, status());
                default -> handlePortScoped(ex, method, path);
            }
        } catch (Exception e) {
            String msg = e.getMessage();
            if (msg == null)
                msg = e.toString();
            log.warn("REST 처리 실패 {} {}: {}", method, path, msg);
            respondJson(ex, 400, Map.of("error", msg));
        }
    }

    private void handlePortScoped(HttpExchange ex, String method, String path) throws Exception {
        if (path.startsWith("/api/ports/")) {
            String rest = path.substring("/api/ports/".length());
            // {id}/traffic/stream
            if (rest.endsWith("/traffic/stream")) {
                if (method.equals("GET"))
                    streamTraffic(ex, rest.substring(0, rest.length() - "/traffic/stream".length()));
                else
                    respondJson(ex, 405, Map.of("error", "메서드를 지원하지 않습니다"));
                return;
            }
            // {id}/traffic?since=
            if (rest.endsWith("/traffic")) {
                if (method.equals("GET")) {
                    String id = rest.substring(0, rest.length() - "/traffic".length());
                    long since = Long.parseLong(queryParam(ex, "since", "0"));
                    respondJson(ex, 200, ports.traffic(id).since(since));
                } else
                    respondJson(ex, 405, Map.of("error", "메서드를 지원하지 않습니다"));
                return;
            }
            // {id}/send
            if (rest.endsWith("/send")) {
                if (method.equals("POST")) {
                    String id = rest.substring(0, rest.length() - "/send".length());
                    JsonNode body = JSON.readTree(ex.getRequestBody());
                    String direction = body.path("direction").asText();
                    String dataBase64 = body.path("dataBase64").asText();
                    byte[] data = Base64.getDecoder().decode(dataBase64);
                    ports.inject(id, direction, data);
                    respondJson(ex, 200, Map.of("sent", data.length));
                } else
                    respondJson(ex, 405, Map.of("error", "메서드를 지원하지 않습니다"));
                return;
            }
            // {id}
            switch (method) {
                case "GET" -> respondJson(ex, 200, ports.get(rest));
                case "PUT" -> {
                    AppConfig.PortSpec spec = JSON.readValue(ex.getRequestBody(), AppConfig.PortSpec.class);
                    respondJson(ex, 200, ports.update(rest, spec));
                }
                case "DELETE" -> {
                    ports.remove(rest);
                    respondJson(ex, 200, Map.of("removed", rest));
                }
                default -> respondJson(ex, 405, Map.of("error", "메서드를 지원하지 않습니다"));
            }
            return;
        }
        respondJson(ex, 404, Map.of("error", "경로를 찾을 수 없습니다"));
    }

    private Map<String, Object> status() throws IOException {
        List<PortView> views = ports.list();
        Map<String, Object> status = new HashMap<>();
        status.put("protocolVersion", ports.protocolVersion());
        status.put("portCount", views.size());
        status.put("virtualCount", views.stream().filter(v -> "VIRTUAL".equals(v.type())).count());
        status.put("realCount", views.stream().filter(v -> "REAL".equals(v.type())).count());
        status.put("ports", views);
        return status;
    }

    private void streamTraffic(HttpExchange ex, String id) {
        TrafficLog traffic;
        try {
            traffic = ports.traffic(id);
        } catch (IOException e) {
            try {
                respondJson(ex, 404, Map.of("error", e.getMessage()));
            } catch (IOException ignored) {
            }
            return;
        }
        BlockingQueue<TrafficLog.Entry> queue = new LinkedBlockingQueue<>(1024);
        traffic.subscribe(queue);
        try {
            ex.getResponseHeaders().set("Content-Type", "text/event-stream; charset=utf-8");
            ex.getResponseHeaders().set("Cache-Control", "no-cache");
            ex.getResponseHeaders().set("Connection", "keep-alive");
            ex.sendResponseHeaders(200, 0); // chunked
            OutputStream out = ex.getResponseBody();
            while (!Thread.currentThread().isInterrupted()) {
                TrafficLog.Entry entry = queue.poll(15, TimeUnit.SECONDS);
                if (entry != null) {
                    String json = JSON.writeValueAsString(entry);
                    String frame = "data: " + json + "\n\n";
                    out.write(frame.getBytes(StandardCharsets.UTF_8));
                    out.flush();
                } else {
                    out.write(": ping\n\n".getBytes(StandardCharsets.UTF_8));
                    out.flush();
                }
            }
        } catch (Exception ignored) {
            // Client disconnected; drop the stream.
        } finally {
            traffic.unsubscribe(queue);
            try {
                ex.close();
            } catch (Exception ignored) {
            }
        }
    }

    private static String queryParam(HttpExchange ex, String name, String def) {
        String q = ex.getRequestURI().getQuery();
        if (q == null)
            return def;
        for (String pair : q.split("&")) {
            int eq = pair.indexOf('=');
            if (eq > 0 && pair.substring(0, eq).equals(name))
                return pair.substring(eq + 1);
        }
        return def;
    }

    // --------------------------------------------------------------- static

    private void handleStatic(HttpExchange ex) throws IOException {
        String path = ex.getRequestURI().getPath();
        Path file = resolveStatic(path);
        byte[] body;
        String contentType;
        if (file == null) {
            body = ("<!doctype html><meta charset=\"utf-8\"><h1>OpenVSP</h1>"
                    + "<p>web/dist 를 찾을 수 없습니다. scripts/build-ui.ps1 로 빌드하세요.</p>")
                    .getBytes(StandardCharsets.UTF_8);
            contentType = "text/html; charset=utf-8";
        } else {
            body = Files.readAllBytes(file);
            contentType = mime(file);
        }
        respond(ex, 200, contentType, body);
    }

    private Path resolveStatic(String path) {
        String rel = path.equals("/") ? "/index.html" : path;
        Path candidate = webRoot.resolve(rel.startsWith("/") ? rel.substring(1) : rel).normalize();
        if (!candidate.startsWith(webRoot.normalize()))
            return null; // path traversal guard
        if (Files.isRegularFile(candidate))
            return candidate;
        // SPA fallback: extensionless / unknown routes serve index.html.
        Path index = webRoot.resolve("index.html").normalize();
        return Files.isRegularFile(index) ? index : null;
    }

    private static String mime(Path file) {
        String name = file.getFileName().toString().toLowerCase();
        if (name.endsWith(".html"))
            return "text/html; charset=utf-8";
        if (name.endsWith(".js") || name.endsWith(".mjs"))
            return "text/javascript; charset=utf-8";
        if (name.endsWith(".css"))
            return "text/css; charset=utf-8";
        if (name.endsWith(".json"))
            return "application/json; charset=utf-8";
        if (name.endsWith(".svg"))
            return "image/svg+xml";
        if (name.endsWith(".png"))
            return "image/png";
        if (name.endsWith(".jpg") || name.endsWith(".jpeg"))
            return "image/jpeg";
        if (name.endsWith(".gif"))
            return "image/gif";
        if (name.endsWith(".ico"))
            return "image/x-icon";
        if (name.endsWith(".woff"))
            return "font/woff";
        if (name.endsWith(".woff2"))
            return "font/woff2";
        if (name.endsWith(".ttf"))
            return "font/ttf";
        if (name.endsWith(".map"))
            return "application/json; charset=utf-8";
        return "application/octet-stream";
    }

    private static void respondJson(HttpExchange ex, int status, Object body) throws IOException {
        respond(ex, status, "application/json; charset=utf-8", JSON.writeValueAsBytes(body));
    }

    private static void respond(HttpExchange ex, int status, String contentType, byte[] body)
            throws IOException {
        ex.getResponseHeaders().set("Content-Type", contentType);
        ex.sendResponseHeaders(status, body.length);
        try (OutputStream out = ex.getResponseBody()) {
            out.write(body);
        }
    }
}
