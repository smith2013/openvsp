# OpenVSP 관리 화면 개선 계획 (v2)

> 대상: 관리 UI + [`ManagementApi`](src/main/java/com/openvsp/app/ManagementApi.java:1) + Java 서비스/설정 모델.
> 목표: ezVSP 수준의 "포트 목록 + 시리얼 속성 + TCP 매핑(가상/실물 COM 모두) + 데이터 송수신 + 설정 저장/불러오기"를 Vue 기반 세련된 관리 화면으로 확장.

---

## 1. 요구사항 ↔ 현재 상태

| # | 요구사항 | 현재 상태 | 격차 |
|---|----------|-----------|------|
| 1 | 기존 openvsp로 설정된 COM 포트가 리스트로 보여야 함 | [`/api/ports`](src/main/java/com/openvsp/app/ManagementApi.java:66)가 `PortId/bound/tcp`만 반환, COM 이름 없음 | COM 이름(COM5/COM10) 조회/표시 필요 |
| 2 | 각 포트에 baudrate 같은 시리얼 속성 정의 | [`AppConfig`](src/main/java/com/openvsp/config/AppConfig.java:14)에 `serial` 없음 | 시리얼 설정 모델 + 저장/적용 필요 |
| 3 | TCP 포트와 클라이언트/서버 매핑 | [`web/index.html`](web/index.html:62)이 mode/host/port 입력만 지원 | 편집 미지원, 저장 미지원 |
| 4 | 간단한 데이터 송수신(화면 표시) | 없음. [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:88)가 조용히 전달만 함 | 트래픽 로그 + 주입 UI 필요 |
| 5 | 변경사항 불러오고 저장 | 시작 시 [`startFromConfig`](src/main/java/com/openvsp/bridge/PortManager.java:42)만 읽음, 쓰기 없음 | REST 기반 저장/불러오기 + 영속화 필요 |
| 6 | **실제(물리) COM 포트도 TCP로 연계** | 브리지가 가상 COM(드라이버 IOCTL)에만 결합 | 물리 COM 지원 + 브리지 추상화 필요 |
| 7 | **Vue 등으로 세련된 화면 구성** | 바닐라 HTML/JS 단일 파일 | Vue SPA + 컴포넌트 라이브러리 전환 필요 |

---

## 2. 목표

1. 포트 목록에 **COM 이름 + 유형(가상/실물) + 시리얼 요약 + TCP 매핑 + 연결 상태**를 표시한다.
2. 포트별 **시리얼 속성**(baudRate/dataBits/stopBits/parity/flowControl)을 정의·편집한다.
3. **가상 COM(OpenVSP)과 실제 물리 COM** 모두를 TCP(CLIENT/SERVER)에 매핑·편집·삭제한다.
4. 포트별 **트래픽 콘솔**에서 양방향 데이터를 실시간으로 보고, 임의 데이터를 주입한다.
5. 설정을 **불러오기(GET)** 하고 **저장(PUT → `config/openvsp.json`)** 하며, 저장 시 변경분을 리콘실리에이션한다.
6. Vue 3 기반의 **세련된 단일 페이지 관리 UI**로 전환한다.

---

## 3. 설계

### 3.1 브리지 추상화: 가상 COM + 물리 COM 통합

현재 [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:17)가 [`Kernel32Bridge`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:22)(드라이버 IOCTL)와 `portId`에 직접 결합되어 있다. 이를 **전송 계층(Transport)** 인터페이스로 일반화한다.

```java
public interface Transport extends AutoCloseable {
    byte[] read(int maxBytes) throws IOException;      // 가용 바이트 비차단 읽기
    void write(byte[] data, int off, int len) throws IOException;
    String name();                                      // 로그/표시용 (예: "COM5", "vport:1")
}
```

- **`VirtualComTransport`**: [`Kernel32Bridge`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:22) + `portId`를 감싼다. `read` = [`readFromCom`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:64)(폴링), `write` = [`writeToCom`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:78).
- **`RealComTransport`**: jSerialComm `SerialPort`를 감싼다. `read` = `bytesAvailable()` 확인 후 비차단 읽기, `write` = `writeBytes()`. 열 때 baudRate/dataBits/stopBits/parity/flowControl을 실제로 적용한다.
- [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:17)는 `Kernel32Bridge` 대신 `Transport`를 받도록 수정 → COM의 유형과 무관하게 동일한 브리지 로직 사용.

```mermaid
flowchart LR
    A[시리얼 앱] -->|ReadFile/WriteFile| V[가상 COM PDO]
    V -->|링 버퍼| VI[VirtualComTransport]
    B[물리 시리얼 장치] -->|Serial.sys| R[실물 COM3]
    R -->|jSerialComm| RI[RealComTransport]
    VI --> T[TcpBridge]
    RI --> T
    T -->|CLIENT/SERVER| N[TCP 소켓]
```

### 3.2 설정 모델 확장

[`AppConfig.java`](src/main/java/com/openvsp/config/AppConfig.java:1)와 [`config/openvsp.json`](config/openvsp.json:1)을 아래로 확장한다.

```json
{
  "driver": { "devicePath": "\\\\.\\OpenVSPControl", "ioctlReadBufferBytes": 4096, "ioctlWriteChunkBytes": 4096 },
  "http": { "port": 9191 },
  "ports": [
    { "type": "VIRTUAL", "comName": null, "serial": { "baudRate": 9600, "dataBits": 8, "stopBits": 1, "parity": "NONE", "flowControl": "NONE" }, "tcp": { "mode": "SERVER", "host": "127.0.0.1", "port": 9100, "connectTimeoutMillis": 5000, "reconnectMillis": 3000, "socketBufferBytes": 65536 } },
    { "type": "REAL", "comName": "COM3", "serial": { "baudRate": 115200, "dataBits": 8, "stopBits": 1, "parity": "NONE", "flowControl": "NONE" }, "tcp": { "mode": "CLIENT", "host": "192.168.0.10", "port": 4001, "connectTimeoutMillis": 5000, "reconnectMillis": 3000, "socketBufferBytes": 65536 } }
  ]
}
```

- 신규 `record Serial(int baudRate, int dataBits, int stopBits, String parity, String flowControl)`.
- `PortSpec` 을 `(String type, String comName, Serial serial, Tcp tcp)` 로 확장. `type ∈ {VIRTUAL, REAL}`.
- `VIRTUAL`: `comName: null` = 시스템 자동 배정(기존 동작). `portId`는 드라이버가 배정.
- `REAL`: `comName` 필수(예: `COM3`), 드라이버와 무관하게 jSerialComm으로 열기.

### 3.3 COM 이름 조회

- **가상 COM**: 드라이버 [`ENUM_PORT_ENTRY`](driver/openvsp_ioctl.h:59)가 `PortId+Flags`만 반환하므로, 1순위로 Java 폴백 — `HKLM\HARDWARE\DEVICEMAP\SERIALCOMM` 읽기. 정확성 확보를 위해 6단계에서 드라이버 `ENUM`에 `ComName` 추가.
- **실물 COM**: jSerialComm `SerialPort.getCommPorts()` / `getSystemPortName()` 로 사용 가능한 물리 COM 목록을 열거해 UI 드롭다운 제공.

### 3.4 데이터 송수신 + 트래픽 로그 (요구사항 4)

[`TcpBridge.bridgeSession`](src/main/java/com/openvsp/bridge/TcpBridge.java:88)은 양방향 바이트가 지나는 유일한 지점이므로 여기에 **트래픽 관찰자**를 꽂는다. UI가 `readFromCom`을 직접 폴링하면 브리지와 링 데이터를 두고 경쟁하므로 금지.

- 신규 `TrafficLog`(포트별, [`PortManager`](src/main/java/com/openvsp/bridge/PortManager.java:19) 소유):
  - 유계 링(최근 N개), 레코드 = `{seq, direction(COM_TO_TCP|TCP_TO_COM), ts, length, hex, ascii}`.
  - `TcpBridge`가 `COM→TCP`(readFromCom 결과)와 `TCP→COM`(writeToCom 입력)마다 `record(...)`.
- 실시간 스트림: **SSE(Server-Sent Events)** — `GET /api/ports/{id}/traffic/stream` (`text/event-stream`)에서 포트별 블로킹 큐로 레코드를 푸시. JDK `HttpServer`는 chunked 응답을 지원하므로 추가 의존성 없이 구현 가능. 폴링 폴백 `GET /api/ports/{id}/traffic?since=`도 병행.
- 주입:
  - `TCP→COM` = 기존 [`writeToCom`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:78) 또는 `RealComTransport.write`.
  - `COM→TCP` = [`TcpBridge.pendingToTcp`](src/main/java/com/openvsp/bridge/TcpBridge.java:28)에 offer → 다음 TCP 세션으로 전달.

### 3.5 설정 불러오기/저장 (요구사항 5)

[`PortManager`](src/main/java/com/openvsp/bridge/PortManager.java:19)가 **설정 소스 오브 트루스**를 갖고, JSON 파일은 그 영속화본이다.

- `PortManager`가 `Path configPath` 보유, 현재 라이브 설정(포트별 type/serial/tcp/comName) 유지.
- 불러오기: `GET /api/config`.
- 저장: `PUT /api/config` → 원자적 쓰기(임시 파일 + rename) + `.bak` 백업.
- 리콘실리에이션: 설정과 현재 상태를 비교해 신규/변경 생성·재적용, 삭제 제거.

### 3.6 시리얼 속성 적용 의미

- **실물 COM**: jSerialComm으로 **실제로 적용**된다(baud/data/stop/parity/flowControl). 물리 장치이므로 설정이 곧 실제 회선 설정.
- **가상 COM**: Java 서비스 소유 메타데이터로 저장·표시. 생성 시 드라이버 COM 초기 상태에 반영(6단계). 최종 시리얼 상태는 시리얼 앱의 `SetCommState`가 우선이며, TCP 바이트는 재구성되지 않는다(물리 변환 없음).

### 3.7 프론트엔드 아키텍처 (Vue 3 SPA)

기존 바닐라 HTML/JS를 **Vue 3 + Vite + TypeScript + Naive UI**로 전환한다.

- **기술 스택**: Vue 3 (`<script setup>`) + Vite + TypeScript + Naive UI(`n-config-provider` 다크/라이트 테마) + `@vicons/ionicons5` 아이콘.
  - Naive UI는 별도 전역 CSS 없이도 현대적·정돈된 컴포넌트를 제공하고 다크 모드를 지원해 "세련된" 관리 화면에 적합.
  - 대안: Element Plus / Ant Design Vue (요구 시 교체 가능).
- **디렉터리 구조**: `web/`을 Vite 프로젝트 루트로 사용.
  - `web/package.json`, `web/vite.config.ts`, `web/index.html`, `web/src/main.ts`, `web/src/App.vue`, `web/src/api/`, `web/src/components/`, `web/src/views/`.
  - 빌드 산출물: `web/dist/`.
- **Java 서비스 제공**: [`ManagementApi`](src/main/java/com/openvsp/app/ManagementApi.java:54)를 정적 서버로 확장 — `web/dist/`를 루트로 서빙하고, 확장자별 MIME(`.js/.css/.svg/.woff2/.ico` 등) 처리 + SPA 폴백(비 API 경로 → `index.html`).
- **빌드 흐름**: `scripts/build-ui.ps1` = `npm ci && npm run build`. `dist/`는 jar와 마찬가지로 빌드 산출물로 커밋. `dist` 미존재 시 Java는 안내 메시지로 폴백.

---

## 4. REST API 확장

| 메서드 | 경로 | 용도 | 비고 |
|--------|------|------|------|
| GET | `/api/ports` | 포트 목록 | 응답에 `type/comName/serial` 추가 |
| POST | `/api/ports` | 포트 생성 | body에 `type/serial/comName/tcp` |
| GET | `/api/ports/{id}` | 포트 상세 | serial/tcp/상태 |
| PUT | `/api/ports/{id}` | 포트 설정 편집 | serial/tcp 변경 + 재적용 |
| DELETE | `/api/ports/{id}` | 포트 삭제 | 기존 유지 |
| GET | `/api/com-ports` | **물리 COM 열거** | jSerialComm `getCommPorts()` |
| POST | `/api/ports/{id}/send` | 데이터 주입 | `{direction, dataBase64}` |
| GET | `/api/ports/{id}/traffic?since=` | 트래픽 로그 | 시퀀스 증분 폴링 |
| GET | `/api/ports/{id}/traffic/stream` | 트래픽 실시간 | SSE |
| GET | `/api/config` | 설정 불러오기 | 전체 설정 |
| PUT | `/api/config` | 설정 저장 | JSON 영속화 + 리콘실리에이션 |
| GET | `/api/status` | 서비스/드라이버 상태 | 버전, 리스너 수 |

---

## 5. UI 개편 ([`web/src`](web/src))

- **레이아웃**: 좌측 사이드바(로고/요약/상태) + 메인 콘텐츠, 상단 툴바(`새로고침 / 저장 / 불러오기`) + 다크/라이트 토글.
- **포트 목록 테이블**: `유형(가상/실물) | COM 이름 | 상태 | 시리얼 요약 | TCP 모드 | TCP 엔드포인트 | 바이트 카운터 | 동작`.
- **포트 추가/편집 드로어·모달**: 유형 선택(가상/실물), 물리 COM 드롭다운([`/api/com-ports`](src/main/java/com/openvsp/app/ManagementApi.java:66)), 시리얼 폼, TCP 폼, `comName`.
- **포트 상세 콘솔**: 실시간 트래픽 로그(HEX/ASCII 토글, 방향 색상 구분, 모노스페이스) + 데이터 전송 입력(방향 선택 + hex/ascii).
- **상태 피드백**: 토스트/인라인 메시지로 저장·적용 결과 표시.

---

## 6. 단계별 구현 계획

### 1단계 — 설정 모델 + 의존성 + 영속화 (Java)
- [`pom.xml`](pom.xml:13)에 **jSerialComm** 의존성 추가
- [`AppConfig.java`](src/main/java/com/openvsp/config/AppConfig.java:1) `Serial/type/comName` 확장
- [`PortManager`](src/main/java/com/openvsp/bridge/PortManager.java:19) 설정 보유·`load/save`·리콘실리에이션
- [`config/openvsp.json`](config/openvsp.json:1) 스키마 갱신

### 2단계 — Transport 추상화 + 물리 COM 지원
- `Transport` 인터페이스, `VirtualComTransport`, `RealComTransport` 신설
- [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:17)를 `Transport` 기반으로 리팩터링
- [`PortManager`](src/main/java/com/openvsp/bridge/PortManager.java:19)가 type에 따라 가상/실물 포트 생성·관리
- 물리 COM 열거(`/api/com-ports`) 및 COM 이름 조회(SERIALCOMM 폴백)

### 3단계 — 트래픽 로그 + 주입 + SSE
- `TrafficLog` 신설, [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:88) 관찰자 연결
- 주입 메서드 + SSE 스트림 구현

### 4단계 — REST 확장 + 정적 서빙
- [`ManagementApi.java`](src/main/java/com/openvsp/app/ManagementApi.java:66)에 4장 엔드포인트 구현
- `web/dist` 정적 서빙 + SPA 폴백 + MIME 처리

### 5단계 — Vue 3 관리 화면
- `web/` Vite 프로젝트 셋업(패키지/설정/진입점)
- 목록·편집 폼·트래픽 콘솔·저장/불러오기·다크 모드 UI 구현
- [`scripts/build-ui.ps1`](scripts/build-ui.ps1) + 빌드 산출물 생성

### 6단계 — 드라이버 직렬 기본값 + COM 이름 정확화 (선택·후속)
- [`OPENVSP_PORT_CONFIG`](driver/openvsp_ioctl.h:44) + `ENUM_PORT_ENTRY.ComName` 확장
- `SET_PORT_CONFIG`/`GET_PORT_CONFIG` 구현, 프로토콜 버전 2로 상향
- 재빌드/재서명/재부팅 후 통합 검증

---

## 7. 검증 계획

1. `mvn package` + `npm run build` 성공, 실행 jar로 서비스 구동.
2. `/api/ports`가 `type/comName/serial/tcp` 포함해 가상 COM5/COM10을 정확히 표시.
3. 실물 COM(예: COM3)을 TCP SERVER로 추가 → 원격에서 접속해 왕복 성공.
4. UI에서 포트 추가/시리얼 속성 지정/저장 → `config/openvsp.json` 확인 → 재기동 후 동일 상태 복원.
5. [`tools/test-roundtrip.ps1`](../tools/test-roundtrip.ps1) 왕복 여전히 PASS(가상).
6. UI 콘솔에서 COM 쪽·TCP 쪽 주입 후 양쪽 수신이 실시간 로그에 표시되는지 확인.
7. 다크/라이트 테마, SPA 새로고침, 비 API 경로 폴백 정상 동작.
8. 드라이버 단계 반영 시: 재부팅 → [`tools/diag-com.ps1`](../tools/diag-com.ps1)로 `GET_BAUD_RATE`/`GET_LINE_CONTROL`이 UI 설정값을 반환하는지 확인.

---

## 8. 리스크 및 고려사항

1. **트래픽 로그 경쟁**: UI가 `readFromCom`을 직접 호출하면 브리지와 링 데이터를 나눠 갖게 된다. 반드시 `TcpBridge` 내부에서만 기록한다.
2. **물리 COM 독점**: 실물 COM은 Java 서비스가 단독 점유(`EXCLUSIVE` 열기)해야 다른 앱과 충돌하지 않는다. 열기 실패 시 "사용 중/부재" 상태를 UI에 명확히 표시한다.
3. **물리 COM 파라미터**: 지원 범위를 벗어난 baud/data/stop/parity는 jSerialComm이 예외를 던지므로 입력 검증과 오류 피드백을 제공한다.
4. **SSE 프록시/버퍼링**: SSE는 chunked 응답이므로 리버스 프록시가 있다면 버퍼링을 꺼야 한다. 폴링 폴백을 병행해 호환성을 확보한다.
5. **COM 이름 정확성(가상)**: 드라이버 미변경 시 레지스트리 폴백은 PDO↔COM 매핑에 의존하므로 경합 시 "미확인" 표시 후 드라이버 확장(6단계)으로 확정한다.
6. **직렬 속성의 의미(가상)**: 물리 변환이 없어 TCP 바이트가 재구성되지 않는다. UI의 시리얼 값은 "기본값/메타데이터"임을 문서화한다.
7. **설정 저장 원자성**: 임시 파일 + rename + `.bak` 백업으로 처리한다.
8. **프론트 빌드 의존성**: Vue는 Node 기반 빌드가 필요하나, 산출물(`web/dist`)은 정적 파일로 제공되어 **런타임 Node 불필요**. 빌드는 `scripts/build-ui.ps1`로 일원화한다.
9. **드라이버 변경 비용**: 6단계는 재부팅이 필요하므로 UI/서비스 기능(1~5단계)과 분리해 배포 리듬을 낮춘다.
