# OpenVSP 다중 포트 아키텍처 및 사용법 (0.9)

이 문서는 OpenVSP-SinglePort를 솔내 시스템 ezVSP와 유사한 **다중 가상 COM 포트 +
TCP 연결 + 웹 관리 UI** 구조로 확장한 설계와 사용법을 설명합니다.

## 1. 개요

단일 OpenVSP.sys 드라이버가 **버스 드라이버 역할**과 **포트(펑션) 드라이버 역할**을
동시에 수행합니다. Java 서비스는 드라이버의 단일 제어 장치를 열고, 관리 IOCTL로
가상 COM 포트를 동적으로 생성/삭제하며, 포트별 데이터 IOCTL로 각 COM 포트를 개별
TCP 엔드포인트(CLIENT 또는 SERVER)에 브리지합니다.

```mermaid
flowchart LR
    UI[웹 관리 UI] -->|HTTP REST| HTTP[임베디드 HttpServer]
    HTTP --> MGR[PortManager]
    MGR -->|관리 IOCTL| CTRL[OpenVSPControl]
    MGR -->|포트별 데이터 IOCTL| CTRL
    CTRL --> P1[COM 포트 1 PDO]
    CTRL --> P2[COM 포트 2 PDO]
    MGR -->|TCP| T1[TCP 1]
    MGR -->|TCP| T2[TCP 2]
    APP1[시리얼 앱 1] --> P1
    APP2[시리얼 앱 2] --> P2
```

## 2. 드라이버 구조

### 2.1 단일 제어 장치 (중요 설계 변경)

WDF는 드라이버당 **제어 장치 객체를 하나만** 만들 수 있습니다
(`WdfControlDeviceInitAllocate` 제약). 따라서 "포트마다 데이터 장치
`\Device\OpenVSPData<id>`를 만든다"는 초기 계획 대신, **하나의 제어 장치
`\Device\OpenVSPControl`** 가 다음을 모두 처리합니다.

- 관리 IOCTL: `CREATE_PORT`, `REMOVE_PORT`, `ENUM_PORTS`, `GET/SET_PORT_CONFIG`
- 포트별 데이터 IOCTL: `SERVICE_READ`, `SERVICE_READ_POLL`, `SERVICE_WRITE`

데이터 IOCTL은 입력 버퍼에 명시적 `PortId`를 담아 어떤 포트의 링 버퍼를 다룰지
결정합니다. ([`openvsp_ioctl.h`](driver/openvsp_ioctl.h:31))

### 2.2 이중 역할 판별

[`driver.c`](driver/driver.c:1)의 `OpenVspEvtDeviceAdd`는 하드웨어 ID로 역할을
구분합니다.

- `Root\OPENVSPBUS` → 버스 FDO 생성 (부모)
- `Root\OPENVSPPORT` → 자식 COM PDO에 대한 펑션 드라이버 역할

### 2.3 포트 컨텍스트

포트별 상태는 [`OPENVSP_PORT_CONTEXT`](driver/openvsp_driver.h:67)에 격리됩니다.

| 필드 | 용도 |
|------|------|
| `PortId` | 포트 식별자 |
| `Pdo` / `ComDevice` | 원시 PDO와 바인딩된 COM 펑션 장치 |
| `PendingServiceReadQueue` | 블로킹 서비스 읽기 대기 큐 |
| `BufferLock` | 포트별 스핀락 (전역 단일 락 병목 제거) |
| `AppToService` / `ServiceToApp` | 256 KiB 링 버퍼 쌍 |
| `PdoName` | 버스↔펑션 상관을 위한 PDO 물리 이름 |

### 2.4 포트 생성/삭제 흐름

- **생성** ([`openvsp_bus.c`](driver/openvsp_bus.c:93)): `NextPortId`를 잠금 하에
  증가시킨 뒤 `WdfPdoInitAllocate` → `WdfPdoInitAssignDeviceID(L"Root\\OPENVSPPORT")`
  → `WdfPdoInitAssignInstanceID(십진수 PortId)` → `WdfDeviceCreate`로 PDO 생성.
- **삭제** ([`openvsp_bus.c`](driver/openvsp_bus.c:137)): 펑션 드라이버가 아직
  바인딩되지 않았으면 즉시 컨텍스트 정리, 바인딩됐으면 `WdfPdoMarkMissing`로
  PnP 정리를 유도합니다.

## 3. Java 서비스 구조

| 컴포넌트 | 파일 | 책임 |
|----------|------|------|
| [`OpenVspMain`](src/main/java/com/openvsp/app/OpenVspMain.java:1) | 진입점 | 설정 로드, PortManager·ManagementApi 구성 |
| [`PortManager`](src/main/java/com/openvsp/bridge/PortManager.java:1) | 포트 관리 | 생성/삭제/조회 + 포트별 `TcpBridge` 수명 관리 |
| [`TcpBridge`](src/main/java/com/openvsp/bridge/TcpBridge.java:1) | 브리지 | 단일 포트 COM↔TCP 브리지 (SERVER/CLIENT) |
| [`Kernel32Bridge`](src/main/java/com/openvsp/nativeio/Kernel32Bridge.java:1) | 네이티브 | JNA `DeviceIoControl` 클라이언트 |
| [`ManagementApi`](src/main/java/com/openvsp/app/ManagementApi.java:1) | REST | JDK 내장 `HttpServer` 기반 REST API + 정적 UI |

### 3.1 REST API

| 메서드 | 경로 | 용도 |
|--------|------|------|
| GET | `/api/ports` | 포트 목록 + 상태 |
| POST | `/api/ports` | 포트 생성 (TCP 설정 JSON) |
| DELETE | `/api/ports/{id}` | 포트 삭제 |
| GET | `/` | 웹 관리 UI ([`web/index.html`](web/index.html:1)) |

### 3.2 설정 모델 ([`config/openvsp.json`](config/openvsp.json:1))

```json
{
  "driver": {
    "devicePath": "\\\\.\\OpenVSPControl",
    "ioctlReadBufferBytes": 4096,
    "ioctlWriteChunkBytes": 4096
  },
  "http": { "port": 8080 },
  "ports": [
    {
      "tcp": {
        "mode": "SERVER",
        "host": "127.0.0.1",
        "port": 9100,
        "connectTimeoutMillis": 5000,
        "reconnectMillis": 3000,
        "socketBufferBytes": 65536
      }
    }
  ]
}
```

- `ports[]` 항목은 시작 시 [`PortManager.startFromConfig`](src/main/java/com/openvsp/bridge/PortManager.java:33)가
  드라이버에 반영합니다.
- TCP 모드는 `SERVER`(수신 대기) 또는 `CLIENT`(연결 시도)입니다.

## 4. 사용법

### 4.1 사전 준비

1. 테스트 서명 활성화: `bcdedit /set testsigning on` 후 재부팅 (Secure Boot 해제).
2. 드라이버 스테이징·서명: `powershell -ExecutionPolicy Bypass -File driver\scripts\stage-dev.ps1 -Configuration Release`.
3. 드라이버 설치: `powershell -ExecutionPolicy Bypass -File driver\scripts\install-dev.ps1`.
4. Java 서비스 빌드: `mvn -DskipTests package`.

### 4.2 서비스 실행

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run-service.ps1
```

관리자 권한이 필요하며, 스크립트가 자동으로 UAC 승격합니다. 서비스가 뜨면
웹 관리 UI가 `http://localhost:8080/` 에서 제공됩니다.

### 4.3 웹 UI로 포트 관리

- 포트 목록에서 각 포트의 `PortId`, 바인딩 상태, TCP 모드/엔드포인트를 확인합니다.
- 상단 폼에서 모드(SERVER/CLIENT)·호스트·TCP 포트를 입력하고 **포트 추가**를 누르면
  새 가상 COM 포트가 생성되고 TCP 브리지가 시작됩니다.
- 행의 **삭제** 버튼으로 포트를 제거합니다.

## 5. 권한 모델

- 제어 장치는 SYSTEM/Administrators 전용 SDDL
  (`D:P(A;;GA;;;SY)(A;;GA;;;BA)`)을 사용합니다.
- 서비스 프로세스 PID 하나가 전역 승인되며, 이후 열리는 모든 핸들이 해당 PID와
  일치해야 IOCTL이 허용됩니다.

## 6. 제약 및 후속 과제

- 포트별 시리얼 설정(baudRate/dataBits 등)은 아직 드라이버에 반영되지 않습니다.
  현재 `OPENVSP_PORT_CONFIG`는 존재 여부 검증만 수행합니다.
- 런타임에서 웹 UI로 생성한 포트는 아직 JSON 파일에 영속화되지 않습니다.
- TCP는 바이트 스트림이므로 애플리케이션 쓰기 경계는 보존되지 않습니다.
- 드라이버 패키지는 여전히 테스트 서명 상태이며 프로덕션 배포 전 프로덕션 서명이
  필요합니다.
