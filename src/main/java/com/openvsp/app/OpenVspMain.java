package com.openvsp.app;

import com.openvsp.bridge.PortManager;
import com.openvsp.config.AppConfig;
import com.openvsp.nativeio.Kernel32Bridge;
import java.nio.file.Path;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

public final class OpenVspMain {
    private static final Logger log = LoggerFactory.getLogger(OpenVspMain.class);

    private OpenVspMain() {
    }

    public static void main(String[] args) throws Exception {
        Path configPath = args.length == 0 ? Path.of("config", "openvsp.json") : Path.of(args[0]);
        AppConfig config = AppConfig.load(configPath);

        Kernel32Bridge device = new Kernel32Bridge(config.driver().devicePath());
        PortManager ports = new PortManager(config.driver(), device, configPath);
        ManagementApi api = new ManagementApi(config.http(), ports, Path.of("web", "dist"));

        log.info("OpenVSP 다중 포트 서비스 시작 (드라이버 프로토콜 {})", device.getProtocolVersion());
        ports.startFromConfig(config.ports());
        api.start();

        Runtime.getRuntime().addShutdownHook(new Thread(() -> {
            log.info("OpenVSP 종료 중");
            api.close();
            ports.close();
            device.close();
        }, "openvsp-shutdown"));

        Thread.currentThread().join();
    }
}
