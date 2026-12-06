# OpenVSP 다중 포트 + 관리 화면 확장 계획 (ezVSP 유사)

## 1. 목표

현재 OpenVSP-SinglePort는 단일 COM 포트를 TCP로 브리지하는 MVP다. 이를 솔내 시스템의 ezVSP처럼 확장한다.

- 관리 화면(웹 UI) 제공
- 여러 개의 가상 시리얼 포트를 **동적으로 생성/삭제**
- 각 포트를 개별 TCP(CLIENT/SERVER)에 연결
- 포트별 시리얼/TCP 설정 관리 및 상태 표시

선택된 구현 방향: **동적 포트 생성(루트 버스 드라이버) + 웹 관리 UI**

## 2. 현재 아키텍처와 다중 포트를 막는 제약

### 2.1 현재 데이터 흐름

```mermaid
flowchart LR
    APP[시리얼 앱] -->|ReadFile/WriteFile COM5| COM[COM 장치]
    COM -->|IRP_MJ_WRITE| A2S[AppToService 링]
    COM -->|IRP_MJ_READ| S2A[ServiceToApp 링]
    SVC[Java 서비스] -->|SERVICE_READ IOCTL| A2S
    SVC -->|SERVICE_WRITE IOCTL| S2A
    SVC -->|TCP| NET[TCP 소켓]
```

### 2.2 단일 포트 하드리밋 근거 (파일 단위)

| 위치 | 제약 |
|------|------|
| [`driver/openvsp_driver.h`](driver/openvsp_driver.h:58) | `OPENVSP_DRIVER_CONTEXT`가 **단일** `ComDevice`, **단일** `AppToService`/`ServiceToApp` 링 쌍, **단일** `ServiceProcessId` 보유 |
| [`driver/driver.c`](driver/driver.c:72) | 두 번째 COM 장치에 `STATUS_DEVICE_BUSY` 반환 (주석: "this MVP intentionally supports one COM endpoint") |
| [`driver/openvsp_ioctl.h`](driver/openvsp_ioctl.h:5) | IOCTL 4개에 포트 식별자가 없음 (암묵적 단일 포트 전제) |
| [`driver/openvsp_control.c`](driver/openvsp_control.c:4) | 컨트롤 장치 1개(`\Device\OpenVSPControl`), SDDL SYSTEM/Admin 전용 |
| [`driver/installer/OpenVSP.inf`](driver/installer/OpenVSP.inf:16) | `Root\OPENVSPPORT` 단일 인스턴스 |
| [`src/main/java/com/openvsp/config/AppConfig.java`](src/main/java/com/openvsp/config/AppConfig.java:6) | 단일 `Driver`+`Tcp` 레코드 |

### 2.3 현재 컨텍스트 구조 (리팩터링 대상)

```c
typedef struct _OPENVSP_DRIVER_CONTEXT {   // 글로벌(단일 포트) 상태
    WDFDEVICE ComDevice;                   // 단일 COM
    WDFDEVICE ControlDevice;
    WDFQUEUE ControlQueue;
    WDFQUEUE PendingServiceReadQueue;
    WDFSPINLOCK BufferLock;
    OPENVSP_RING AppToService;             // 단일 링 쌍
    OPENVSP_RING ServiceToApp;
    ULONG ServiceProcessId;
    ULONG ServiceHandleCount;
} OPENVSP_DRIVER_CONTEXT;
```

## 3. 목표 아키텍처

단일 OpenVSP.sys가 **버스 역할**과 **포트(펑션) 역할**을 동시에 수행한다.

```mermaid
flowchart TD
    UI[웹 관리 UI 브라우저] -->|HTTP REST| HTTP[임베디드 HTTP 서버]
    HTTP --> MGR[PortManager 서비스]
    MGR -->|CREATE/REMOVE/ENUM IOCTL| CTRL[컨트롤 장치 OpenVSPControl]
    MGR -->|포트별 DATA IOCTL| D1[데이터 장치 OpenVSPData1]
    MGR -->|포트별 DATA IOCTL| D2[데이터 장치 OpenVSPData2]
    BUS[버스 드라이버 OpenVSP.sys] -->|PDO 생성| P1[COM PDO 포트1]
    BUS -->|PDO 생성| P2[COM PDO 포트2]
    D1 -->|포트1 링 버퍼| P1
    D2 -->|포트2 링 버퍼| P2
    MGR -->|TCP CLIENT/SERVER| T1[TCP 소켓1]
    MGR -->|TCP CLIENT/SERVER| T2[TCP 소켓2]
    APP1[시리얼 앱1] -->|ReadFile/WriteFile| P1
    APP2[시리얼 앱2] -->|ReadFile/WriteFile| P2
```

### 3.1 드라이버: 버스 컨텍스트 + 포트 컨텍스트 분리

```c
// 글로벌(버스) 상태
typedef struct _OPENVSP_BUS_CONTEXT {
    WDFDRIVER Driver;
    WDFDEVICE ControlDevice;      // 관리용: \Device\OpenVSPControl
    WDFQUEUE  ControlQueue;       // 관리 IOCTL 큐
    WDFSPINLOCK PortListLock;
    LIST_ENTRY PortList;          // OPENVSP_PORT_CONTEXT 목록
    ULONG NextPortId;
    ULONG ServiceProcessId;       // 단일 관리 서비스 PID (전역 승인)
    ULONG ServiceHandleCount;
} OPENVSP_BUS_CONTEXT;

// 포트별 상태
typedef struct _OPENVSP_PORT_CONTEXT {
    LIST_ENTRY ListEntry;
    ULONG PortId;
    PWCHAR ComName;               // 예: "COM5"
    WDFDEVICE ComDevice;          // 자식 PDO (시리얼 의미)
    WDFDEVICE DataDevice;         // 데이터 장치 \Device\OpenVSPData<id>
    WDFQUEUE  PendingServiceReadQueue;
    WDFSPINLOCK BufferLock;
    OPENVSP_RING AppToService;    // COM -> TCP
    OPENVSP_RING ServiceToApp;    // TCP -> COM
} OPENVSP_PORT_CONTEXT;
```

- 기존 `OPENVSP_DEVICE_CONTEXT`는 **COM PDO의 시리얼 상태**(Timeouts, BaudRate, LineControl, WaitMask 등)를 계속 담고, 여기에 `PORT_CONTEXT*` 역참조를 추가한다.
- 링 쌍·`PendingServiceReadQueue`·`BufferLock`은 드라이버 컨텍스트에서 **포트 컨텍스트로 이동**한다.

### 3.2 드라이버: 이중 역할 (bus + function)

- 루트 열거 버스 장치: `Root\OPENVSPBUS` (INF Models에 추가)
- 동적 자식 PDO: `Root\OPENVSPPORT` (기존 ID 재사용, 인스턴스 ID로 포트 구분)

`OpenVspEvtDeviceAdd`에서 장치 역할 판별:
- `WdfDeviceAllocAndQueryProperty(DevicePropertyHardwareID)`가 `Root\OPENVSPBUS`이면 **버스 역할**: 컨트롤 장치 생성 + 버스 컨텍스트 초기화
- `Root\OPENVSPPORT`이면 **포트 역할**: 시리얼 의미 구성 + `PortId`(인스턴스 ID에서 복원)로 포트 컨텍스트에 연결

### 3.3 동적 PDO 생성 흐름

`IOCTL_OPENVSP_CREATE_PORT` 수신 시:
1. `WdfPdoInitAllocate(busFdo)` 로 PDO 초기화
2. `WdfPdoInitAssignDeviceID(L"Root\\OPENVSPPORT")`, `WdfPdoInitAssignInstanceID(PortId 문자열)` 지정
3. `WdfDeviceCreate` 로 PDO 생성 → PnP가 `Root\OPENVSPPORT`에 바인딩된 OpenVSP.sys를 펑션 드라이버로 로드
4. Ports 클래스 설치자가 각 인스턴스에 고유 COM 번호를 부여하고 `PortName` 기록 (현재 [`openvsp_comidentity.c`](driver/openvsp_comidentity.c:17) 로직 재사용)
5. 버스가 데이터 장치 `\Device\OpenVSPData<PortId>` 생성 → 포트 컨텍스트의 링과 연결

`IOCTL_OPENVSP_REMOVE_PORT` 수신 시:
1. 해당 포트의 데이터 장치 파괴
2. 자식 PDO를 `WdfPdoMarkMissing`/제거 → PnP 정리
3. 포트 컨텍스트를 리스트에서 제거·해제

### 3.4 IOCTL 확장 ([`driver/openvsp_ioctl.h`](driver/openvsp_ioctl.h:1))

**관리 IOCTL (컨트롤 장치)**
| 매크로 | 코드 | 방향 | 용도 |
|--------|------|------|------|
| `IOCTL_OPENVSP_CREATE_PORT` | 0x810 | IN: 포트 설정, OUT: PortId | 포트 생성 |
| `IOCTL_OPENVSP_REMOVE_PORT` | 0x811 | IN: PortId | 포트 삭제 |
| `IOCTL_OPENVSP_ENUM_PORTS` | 0x812 | OUT: 포트 목록 | 포트 조회 |
| `IOCTL_OPENVSP_GET_PORT_CONFIG` | 0x813 | IN: PortId, OUT: 설정 | 설정 조회 |
| `IOCTL_OPENVSP_SET_PORT_CONFIG` | 0x814 | IN: PortId+설정 | 설정 변경 |
| `IOCTL_OPENVSP_GET_VERSION` | 0x802 | OUT: 버전 | 기존 유지 |

**데이터 IOCTL (포트별 데이터 장치)**
| 매크로 | 코드 | 비고 |
|--------|------|------|
| `IOCTL_OPENVSP_SERVICE_READ` | 0x800 | 포트 스코프로 재사용 |
| `IOCTL_OPENVSP_SERVICE_WRITE` | 0x801 | 포트 스코프로 재사용 |
| `IOCTL_OPENVSP_SERVICE_READ_POLL` | 0x803 | 포트 스코프로 재사용 |

데이터 IOCTL은 기존 [`openvsp_control.c`](driver/openvsp_control.c:114)의 로직을 거의 그대로 재사용하되, `ctx`를 **포트 컨텍스트**로 바꾸면 된다. 포트 식별은 데이터 장치 자체(어느 `OpenVSPData<id>`인지)로 결정되어 별도 헤더 디먹스가 불필요하다.

### 3.5 권한 모델

- 컨트롤 장치와 모든 데이터 장치는 SYSTEM/Admin SDDL 유지 (`D:P(A;;GA;;;SY)(A;;GA;;;BA)`)
- 서비스 PID 승인은 **버스 컨텍스트의 전역 `ServiceProcessId`** 하나로 통일 (단일 관리 서비스가 모든 포트 관리)

## 4. Java 서비스 재설계

### 4.1 컴포넌트

| 컴포넌트 | 책임 | 기존 대비 |
|----------|------|-----------|
| `PortManager` | 컨트롤 장치 개방, 포트 생성/삭제/조회, 포트별 `Kernel32Bridge`+`TcpBridge` 수명 관리 | 신규 (기존 `OpenVspMain` 대체) |
| `Kernel32Bridge` | 데이터 장치 하나와 IOCTL 송수신 | 재사용 (장치 경로만 포트별로 변경) |
| `TcpBridge` | 단일 포트의 COM↔TCP 브리지 | 재사용 (설정만 포트별로 변경) |
| `HttpServer` | 임베디드 HTTP + REST API | 신규 (JDK `com.sun.net.httpserver.HttpServer`) |
| 웹 UI 정적 자원 | HTML/JS/CSS | 신규 |

### 4.2 REST API

| 메서드 | 경로 | 용도 |
|--------|------|------|
| GET | `/api/ports` | 포트 목록 + 상태 |
| POST | `/api/ports` | 포트 생성 |
| DELETE | `/api/ports/{id}` | 포트 삭제 |
| GET | `/api/ports/{id}` | 포트 상세/설정 |
| PUT | `/api/ports/{id}` | 포트 설정 변경 |
| GET | `/api/status` | 서비스/드라이버 상태 |

JSON 직렬화는 기존 Jackson 재사용.

### 4.3 설정 모델 확장 ([`config/openvsp.json`](config/openvsp.json:1))

단일 `driver`+`tcp`에서 관리/포트 배열 모델로 전환:

```json
{
  "management": {
    "controlDevicePath": "\\\\.\\OpenVSPControl",
    "httpHost": "127.0.0.1",
    "httpPort": 8080,
    "ioctlReadBufferBytes": 4096,
    "ioctlWriteChunkBytes": 4096
  },
  "ports": [
    {
      "comName": null,
      "tcp": { "mode": "SERVER", "host": "127.0.0.1", "port": 9100, "connectTimeoutMillis": 5000, "reconnectMillis": 3000, "socketBufferBytes": 65536 },
      "serial": { "baudRate": 9600, "dataBits": 8, "stopBits": 1, "parity": "NONE" }
    }
  ]
}
```

- `ports` 항목은 시작 시 `PortManager`가 드라이버에 반영(리콘실리에이션)하고, 웹 UI 변경 시 JSON 파일에 영속화한다.
- `comName: null`이면 시스템이 자동 배정.

## 5. 웹 관리 UI

- 단일 페이지(HTML+바닐라 JS)로, 별도 프론트 빌드 없이 jar의 정적 리소스로 제공
- 포트 테이블: COM 이름, TCP 모드/호스트/포트, 연결 상태, 바이트 카운터
- 포트 생성/삭제 폼, 포트별 설정 편집
- 주기적 폴링으로 상태 갱신

## 6. 단계별 구현 계획

### 1단계 — 드라이버 다중 인스턴스 리팩터링 (리스크 낮춤)
- [`openvsp_driver.h`](driver/openvsp_driver.h:58)에 `OPENVSP_PORT_CONTEXT` 도입, 링/큐를 포트로 이동
- [`driver.c`](driver/driver.c:72)의 `STATUS_DEVICE_BUSY` 가드 제거
- `Root\OPENVSPPORT` 다중 인스턴스가 각각 독립 COM으로 동작하는지 검증

### 2단계 — 버스 드라이버화 + 동적 PDO
- INF에 `Root\OPENVSPBUS` 추가, `OpenVspEvtDeviceAdd` 역할 분기
- `CREATE_PORT`/`REMOVE_PORT`에서 PDO 생성/제거, 인스턴스 ID로 포트 상관
- 컨트롤 장치를 관리 전용으로, 포트별 데이터 장치 신설

### 3단계 — 관리 IOCTL + Java 네이티브 계층
- [`openvsp_ioctl.h`](driver/openvsp_ioctl.h:1) 확장, [`openvsp_control.c`](driver/openvsp_control.c:114)에 관리 핸들러 구현
- [`BridgeIoctl.java`](src/main/java/com/openvsp/nativeio/BridgeIoctl.java:1)에 상수/구조체 추가

### 4단계 — Java PortManager + 다중 브리지
- `OpenVspMain`을 `PortManager` 기반으로 재작성
- 포트별 `Kernel32Bridge`/`TcpBridge` 생성·관리, 시작 시 config 리콘실리에이션

### 5단계 — 임베디드 HTTP + 웹 UI
- `HttpServer` + REST API 구현
- HTML/JS 관리 화면 구현

### 6단계 — 통합 테스트 + 문서화
- 다중 포트 생성/삭제/동시 브리지/재연결 테스트
- 다중 포트 아키텍처·사용법 한글 문서화

## 7. 리스크 및 고려사항

1. **동적 PDO + Ports 클래스 COM 명명**: 동적 자식 PDO가 Ports 클래스 설치자의 `PortName` 자동 배정을 받도록 하드웨어 ID와 INF를 정확히 맞춰야 한다. 실패 시 수동 COM 배정 + `SERIALCOMM` 등록 폴백([`openvsp_comidentity.c`](driver/openvsp_comidentity.c:59) 참조).
2. **버스/포트 역할 분기**: `EvtDeviceAdd`에서 하드웨어 ID로 역할을 확실히 판별해야 버스 장치가 COM 포트로 오인되는 것을 막는다.
3. **스핀락 경합**: 포트별 `BufferLock` 분리로 전역 단일 락 병목 제거. 포트 목록은 별도 `PortListLock`으로 보호.
4. **PnP 정리 순서**: `REMOVE_PORT` 시 PDO 제거 전에 데이터 장치/큐/링을 정리해야 좀비 요청·재진입을 방지한다.
5. **서명**: 기존 테스트 서명 경로 유지. 다중 포트도 동일하게 `testsigning` + Secure Boot OFF 환경에서 검증.
6. **단일 서비스 승인**: 한 관리 서비스가 모든 포트를 점유하는 현재 모델 유지(멀티 서비스 경합은 범위 외).
