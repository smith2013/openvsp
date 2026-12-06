# OpenVSP-SinglePort 0.9.0 — 빌드·패키징·배포 절차

이 문서는 OpenVSP-SinglePort(이하 OpenVSP)를 **다른 PC에 설치·운용**하기 위한
세밀한 절차를 담고 있습니다. 개발 PC에서 소스로부터 배포 패키지를 만드는
방법부터, 대상 PC에서 드라이버 설치 → 서비스 실행 → 동작 검증 → 제거까지
순서대로 다룹니다.

> **간편 실행**: 모든 절차를 한 화면의 GUI로 수행하는
> [`scripts/deploy-tool.ps1`](../scripts/deploy-tool.ps1)을 제공합니다.
> 아래 "0. 배포 유틸리티"를 먼저 참고하세요. 수동 절차가 필요할 때만
> 4~10절을 따르면 됩니다.

---

## 0. 배포 유틸리티 (GUI) — 권장 진입점

[`scripts/deploy-tool.ps1`](../scripts/deploy-tool.ps1)은 **빌드 PC**와
**설치 PC** 두 역할의 전 과정을 하나의 창에서 처리합니다. 별도 설치가
필요 없이 Windows PowerShell(5.1, 기본 탑재) + WPF로 동작합니다.

```powershell
# 프로젝트 루트에서 (관리자 권한이 없으면 자동으로 UAC 승격됨)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy-tool.ps1
```

### 화면 구성

- **상단** — 작업 모드 선택
  - `① 빌드 PC — 패키지 만들기`: 소스에서 배포 패키지를 만든다.
  - `② 설치 PC — 설치·실행`: 받아온 패키지를 설치하고 실행한다.
- **왼쪽** — PC 환경 조사(자동). 운영체제, 관리자 권한, 테스트 서명, JDK 21,
  devcon.exe, WDK, Maven, Node.js, winget, 드라이버 설치 여부, 서비스(9191)
  응답 여부를 한눈에 표시한다.
- **오른쪽** — 실행할 작업 버튼.
- **하단** — 실행 로그(실시간).

### 빌드 PC 작업 버튼

| 버튼 | 동작 |
|---|---|
| `전체 빌드` | Java 서비스 → 관리 UI → 드라이버 → 스테이징/서명을 순서대로 한 번에 실행 |
| `1. Java 서비스 빌드` | `mvn clean package` → uber-jar |
| `2. 관리 UI 빌드` | `npm run build` → `web/dist` |
| `3. 드라이버 빌드` | MSBuild Release → `OpenVSP.sys` |
| `4. 드라이버 스테이징` | stampinf + Inf2Cat + 테스트 서명 → `driver/staging` |
| `5. 배포 패키지 생성` | `openvsp-deploy/` 폴더 생성 (아래 구성 참조) |

### 설치 PC 작업 버튼

| 버튼 | 동작 |
|---|---|
| `1. JDK 21 설치` | `winget`으로 Temurin 21 JDK 자동 설치 |
| `2. 테스트 서명 활성화` | `bcdedit /set testsigning on` (**이후 재부팅 필수**) |
| `3. 드라이버 설치` | 동봉된 `install-driver.ps1` 실행 (pnputil + devcon) |
| `4. 서비스 실행` | 동봉된 `run-service.ps1`을 새 콘솔 창에서 실행 |
| `5. 동작 검증` | `/api/status`·`/api/ports` 조회 + `test-roundtrip.ps1` 왕복 테스트 |

### 배포 패키지 자동 생성 결과 (`openvsp-deploy/`)

`5. 배포 패키지 생성`을 누르면 `openvsp-deploy/` 폴더가 만들어지고 다음이
포함됩니다. 이 폴더를 **그대로** USB/공유폴더 등으로 설치 PC에 옮기면 됩니다.

```
openvsp-deploy/
├── OpenVSP.sys / OpenVSP.inf / OpenVSPPort.inf
├── openvsp.cat / openvspport.cat / OpenVSPTest.cer
├── openvsp-single-port-0.9.0.jar
├── web/dist/                     ← 관리 UI
├── config/openvsp.json
├── tools/                        ← devcon.exe + 테스트/채팅 도구
├── install-driver.ps1            ← (자동 생성)
├── remove-driver.ps1             ← (자동 생성)
└── run-service.ps1               ← (자동 생성)
```

> 설치 PC에는 WDK가 없어도 되도록 `tools/devcon.exe`가 자동 동봉됩니다.

---

---

## 1. 시스템 구성 요약

OpenVSP는 다음 세 구성요소로 이루어집니다.

| 구성요소 | 기술 | 산출물 | 비고 |
|---|---|---|---|
| 커널 드라이버 | KMDF 1.15 x64 | `OpenVSP.sys` | 단일 바이너리가 **버스 열거자**(`Root\OPENVSPBUS`)와 **기능 드라이버**(동적 `Root\OPENVSPPORT` 자식 PDO) 역할을 겸함 |
| 브리지 서비스 | Java 21 | `openvsp-single-port-0.9.0.jar` | JNA로 드라이버 제어장치 IOCTL 호출, JDK HttpServer + SSE, jSerialComm으로 물리 COM 접근 |
| 관리 UI | Vue 3 (Vite) | `web/dist/*` (정적 파일) | 브라우저에서 `http://127.0.0.1:9191` 접속 |

핵심 사실:

- 드라이버 제어장치: `\\.\OpenVSPControl`
- 프로토콜 버전: **v2** (`OPENVSP_PORT_CONFIG` 16바이트, `OPENVSP_ENUM_PORT_ENTRY`
  40바이트 + `WCHAR ComName[16]`)
- INF는 **2개**다. 하나의 INF는 클래스 1개만 선언 가능하므로
  - [`OpenVSP.inf`](../driver/installer/OpenVSP.inf) — `Class=System`, 버스 열거자
  - [`OpenVSPPort.inf`](../driver/installer/OpenVSPPort.inf) — `Class=Ports`, 동적 COM 자식
- 서비스 실행 파일은 Maven shade 플러그인이 만든 **자립형 uber-jar**
  (jna/jSerialComm/jackson/slf4j/logback 모두 포함)라 별도 라이브러리 폴더가 필요 없다.

---

## 2. 대상 PC 사전 요구사항 (반드시 확인)

운용(설치)할 PC는 다음을 만족해야 합니다.

| 항목 | 요구사항 | 확인 방법 |
|---|---|---|
| OS | Windows 10/11 **x64** (빌드 17763 이상 권장) | `winver` |
| 테스트 서명 | `testsigning on` (재부팅 필요) | `bcdedit` 또는 `bcdedit /enum {current}` |
| 관리자 권한 | 드라이버 설치/서비스 실행에 필요 | 설치 명령은 전부 **관리자 PowerShell** |
| Java 런타임 | **JDK 21** (x64) | `java -version` |
| devcon.exe | WDK Tools의 x64 devcon | 아래 2.1 참조 |
| 인증서 신뢰 | 'OpenVSP Test Cert'가 LocalMachine Root + TrustedPublisher에 등록 | 아래 4단계에서 등록 |

> 참고: 대상 PC에 **빌드 도구(WDK 전체, Visual Studio, Maven, Node)는 불필요**하다.
> 배포 패키지에는 이미 빌드된 `.sys`, `.jar`, `web/dist`가 포함된다. 다만
> 드라이버 설치 단계에서 `devcon.exe` 하나만은 필요하므로, WDK Tools를 설치하거나
> 아래처럼 `devcon.exe`를 패키지에 동봉해야 한다.

### 2.1 devcon.exe 준비 (둘 중 택일)

**방법 A — WDK Tools 설치** (간단, 용량 큼)
1. [Windows 11 WDK](https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk) 설치
2. 설치 후 `C:\Program Files (x86)\Windows Kits\10\Tools\<버전>\x64\devcon.exe` 경로가
   [`install-dev.ps1`](../driver/scripts/install-dev.ps1)의 자동 탐색 목록에 잡힌다.

**방법 B — devcon.exe만 동봉** (권장, 용량 작음)
1. 개발 PC에서 devcon.exe를 복사해 패키지에 포함
2. 설치 스크립트가 찾을 수 있도록 `C:\Program Files (x86)\Windows Kits\10\Tools\10.0.28000.0\x64\devcon.exe`
   경로로 복사하거나, [`install-dev.ps1`](../driver/scripts/install-dev.ps1)의
   탐색 목록/경로를 대상 환경에 맞게 수정한다.

---

## 3. 배포 패키지 구성 (이 파일들이 대상 PC로 가야 함)

개발 PC에서 아래 산출물을 한 폴더(예: `openvsp-deploy/`)에 모은다.

```
openvsp-deploy/
├── OpenVSP.sys              ← 드라이버 바이너리 (Release)
├── OpenVSP.inf              ← 버스 열거자 INF
├── OpenVSPPort.inf          ← COM 자식 INF
├── openvsp.cat              ← OpenVSP.inf 카탈로그 (테스트 서명됨)
├── openvspport.cat          ← OpenVSPPort.inf 카탈로그 (테스트 서명됨)
├── OpenVSPTest.cer          ← 테스트 코드서명 인증서 (공개키)
├── openvsp-single-port-0.9.0.jar   ← 자립형 서비스 jar
├── web/
│   └── dist/                ← 빌드된 관리 UI 정적 파일 전체
├── config/
│   └── openvsp.json         ← 운용용 설정 (포트/COM/TCP)
├── scripts/
│   ├── run-service.ps1      ← 서비스 실행
│   ├── install-driver.ps1   ← (대상 PC용 설치 스크립트, 6.2 참조)
│   └── remove-driver.ps1    ← (대상 PC용 제거 스크립트)
└── tools/
    ├── test-roundtrip.ps1   ← 왕복 검증
    ├── tcp-chat.ps1         ← TCP 피어 (대화 시뮬레이션)
    └── serial-chat.ps1      ← Serial 피어 (대화 시뮬레이션)
```

`driver/staging/` 폴더가 바로 드라이버 패키지 6개 파일(`OpenVSP.sys`, INF 2개,
CAT 2개, CER 1개)을 담고 있으므로 이를 그대로 복사하면 된다.

---

## 4. 개발 PC에서 빌드 (1회)

소스에서 배포 산출물을 만드는 전체 절차다. 순서는 **서비스 → UI → 드라이버 → 스테이징**이다.

### 4.1 Java 서비스 빌드 (uber-jar)

```powershell
# 프로젝트 루트에서
mvn -f pom.xml clean package
```

- 산출물: `target/openvsp-single-port-0.9.0.jar` (shade 적용, mainClass
  `com.openvsp.app.OpenVspMain`)
- `maven.compiler.release=21`이므로 **JDK 21**에서 빌드해야 한다.

### 4.2 관리 UI 빌드 (web/dist)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build-ui.ps1
```

- Node.js + npm 필요(빌드 시에만, 런타임엔 불필요)
- 산출물: `web/dist/*` (정적 파일)
- `package-lock.json`이 있으므로 `npm ci`로 설치 후 `npm run build`를 수행한다.

### 4.3 드라이버 빌드 (Release)

```powershell
powershell -ExecutionPolicy Bypass -File scripts/build-driver.ps1 -Configuration Release
```

- Visual Studio C++ 빌드 도구 + WDK 필요
- 산출물: `driver/bin/x64/Release/OpenVSP.sys`

### 4.4 드라이버 스테이징 + 카탈로그 생성 + 테스트 서명

```powershell
# 관리자 PowerShell에서
powershell -ExecutionPolicy Bypass -File driver/scripts/stage-dev.ps1 -Configuration Release
```

이 스크립트가 수행하는 일:

1. `driver/staging/` 초기화 후 `OpenVSP.sys` 복사
2. 두 INF를 복사하고 `stampinf`로 스탬핑 (DriverVer를 **UTC 날짜**로 고정 —
   KST 자정 직후 로컬 날짜가 UTC보다 하루 앞서 Inf2Cat이 "postdated"로 거부하는
   문제를 회피)
3. `Inf2Cat`으로 INF별 카탈로그(`.cat`) 생성
4. 자체 서명 코드서명 인증서 **'OpenVSP Test Cert'** 생성(없으면) 및
   `LocalMachine\My` 저장
5. 인증서를 `LocalMachine\Root` + `LocalMachine\TrustedPublisher`에 가져오기
   (커널 모드 서명 검증에 필수)
6. `signtool sign /sm /fd SHA256`으로 각 카탈로그 테스트 서명

산출물(최종 드라이버 패키지): `driver/staging/` 아래 6개 파일.

---

## 5. 대상 PC 설치 절차 (세밀 단계)

아래는 **모든 명령을 관리자 PowerShell**에서 실행한다.

### 5.1 테스트 서명 활성화 (1회, 재부팅 필요)

```powershell
bcdedit /set testsigning on
```

그 다음 **재부팅**한다. 재부팅 후 데스크톱 우하단에 "테스트 모드" 워터마크가
보이면 활성화된 것이다.

> 테스트 서명을 켜지 않으면 커널 서명 검증이 실패해 드라이버가 로드되지 않는다.

### 5.2 드라이버 패키지 설치

대상 PC에는 `driver/staging`의 6개 파일과 `devcon.exe`가 준비되어 있어야 한다.

[`install-dev.ps1`](../driver/scripts/install-dev.ps1)의 로직을 그대로 따르며,
수동으로는 다음 순서다.

```powershell
# 1) 드라이버 패키지 2개를 드라이버 스토어에 추가
pnputil.exe /add-driver OpenVSP.inf
pnputil.exe /add-driver OpenVSPPort.inf

# 2) 버스 열거자 노드를 생성 (devcon.exe 필요)
& "<devcon 경로>" install OpenVSP.inf 'Root\OPENVSPBUS'
```

> 주의: `pnputil`은 스테이징 폴더의 INF를 참조하므로, INF 옆에 동명의
> `OpenVSP.sys`와 카탈로그(`openvsp.cat`, `openvspport.cat`)가 **같은 폴더에**
> 있어야 한다. `driver/staging/`을 통째로 복사하면 이 조건이 만족된다.

### 5.3 재부팅

드라이버 `.sys`가 커널에 매핑되려면 **재부팅이 필요**하다. 설치 직후
`sc start OpenVSP`는 제어장치가 아직 없을 수 있으므로, 재부팅 후 다음 단계로
넘어간다.

### 5.4 COM 포트 생성 확인

재부팅 후 서비스가 포트를 생성하면 장치 관리자 **"포트(COM 및 LPT)"** 항목에
동적 COM 포트가 나타난다. 포트는 서비스 시작 시 설정의 `VIRTUAL` 포트에 대해
IOCTL로 동적으로 생성된다.

---

## 6. 서비스 실행

[`run-service.ps1`](../scripts/run-service.ps1)은 다음을 자동 처리한다.

- 관리자 권한 확인 → 아니면 UAC로 재실행
- JDK 21 우선 탐색 (`C:\Program Files\Eclipse Adoptium\jdk-21.*\bin\java.exe`
  → `JAVA_HOME` → `PATH` 순)
- `--enable-native-access=ALL-UNNAMED` 플래그로 JNA 네이티브 접근 활성화
- jar 실행 + 설정 경로 전달

```powershell
# 프로젝트 루트(또는 배포 폴더 루트)에서
powershell -ExecutionPolicy Bypass -File scripts/run-service.ps1
# 또는 명시적 설정 경로
powershell -ExecutionPolicy Bypass -File scripts/run-service.ps1 -Config "config\openvsp.json"
```

서비스는 다음을 엽니다.

- 관리 UI/API: `http://127.0.0.1:9191` (설정 `http.port`)
- TCP 브리지 포트: 설정의 각 포트 `tcp.port` (기본 9100)

### 6.1 실행 시 상대경로 주의

[`OpenVspMain.java`](../src/main/java/com/openvsp/app/OpenVspMain.java)은
기본적으로 **작업 디렉터리 기준** 상대경로를 사용한다.

- 설정 기본값: `config/openvsp.json`
- 웹 루트: `web/dist`

따라서 서비스는 반드시 **`config/`와 `web/dist/`가 존재하는 폴더를 작업 디렉터리로**
실행해야 한다. 배포 폴더 구조(3절)를 유지하면 그대로 만족된다.

### 6.2 대상 PC용 설치/제거 스크립트 작성

개발 PC의 스크립트는 WDK/빌드 경로를 가정한다. 대상 PC에는 WDK가 없으므로
`devcon.exe` 경로만 조정한 단순화된 스크립트를 동봉하는 것이 좋다. 핵심 명령은
5.2와 동일하며, `devcon.exe`를 패키지에 넣고 절대/상대 경로로 직접 호출한다.

---

## 7. 동작 검증

### 7.1 서비스/드라이버 상태 확인

```powershell
# 프로토콜 버전이 2인지 확인 (v2 = COM 이름 정확화 반영본)
curl.exe -s http://127.0.0.1:9191/api/status

# 포트 목록 (comName 확인)
curl.exe -s http://127.0.0.1:9191/api/ports

# 물리 COM 포트 목록 (jSerialComm)
curl.exe -s http://127.0.0.1:9191/api/com-ports
```

정상이면 `protocolVersion: 2`, 각 VIRTUAL 포트에 `comName`(예: `COM10`)이
표시되어야 한다.

### 7.2 양방향 왕복 테스트 (자동)

```powershell
powershell -ExecutionPolicy Bypass -File tools/test-roundtrip.ps1
```

이 스크립트는 COM→TCP와 TCP→COM 양방향을 검증하며, 시작 시
`DiscardInBuffer()`/`DiscardOutBuffer()`로 이전 실행의 링 잔여 바이트를
비우고 `ROUND-TRIP PASS`를 출력해야 한다.

### 7.3 대화형 피어로 실시간 확인

서로 다른 터미널 2개에서 각각 실행한다.

```powershell
# 터미널 A — Serial 쪽 (예: COM10)
powershell -ExecutionPolicy Bypass -File tools/serial-chat.ps1

# 터미널 B — TCP 쪽 (127.0.0.1:9100)
powershell -ExecutionPolicy Bypass -File tools/tcp-chat.ps1
```

한쪽에서 입력한 문자열이 반대쪽에 `[SER]`/`[TCP]`로 출력되면 브리지가
정상 동작하는 것이다.

---

## 8. 제거 절차

```powershell
# 관리자 PowerShell에서
powershell -ExecutionPolicy Bypass -File driver/scripts/remove-dev.ps1
```

수동 순서는 다음과 같다.

1. `devcon remove 'Root\OPENVSPPORT'` — 동적 COM 자식 제거
2. `devcon remove 'Root\OPENVSPBUS'` — 버스 열거자 제거
3. `pnputil /delete-driver oemXXX.inf /force` — `OPENVSP` 문자열을 포함하는
   모든 가져온 드라이버 패키지 삭제

---

## 9. 문제 해결 (Troubleshooting)

| 증상 | 원인/해결 |
|---|---|
| 드라이버 로드 실패 | `bcdedit /enum {current}`에서 `testsigning Yes` 확인. 아니면 5.1 재실행 + 재부팅 |
| `BindException: Address already in use` | **두 포트의 `tcp.port`가 중복**(예: 둘 다 9100). 10절 참조 |
| `protocolVersion=1` | 이전 버전 `.sys`가 로드됨. Release 재빌드 + 재스테이징 + 재설치 + 재부팅 필요 |
| COM→TCP 앞에 `dfdf...` 쓰레기 | 이전 실행의 링 잔여 데이터. `DiscardInBuffer()`/`DiscardOutBuffer()`로 비우고 재시도 |
| `sc stop OpenVSP` → 오류 1052 | 정상. `.sys`는 부팅 시 매핑되므로 교체 시 재부팅 필요 |
| Java 시작 실패 | JDK 21 x64 설치 또는 `JAVA_HOME` 설정 확인. 다른 버전 JDK는 jSerialComm 네이티브 로드 오류 가능 |
| COM 목록 비어있음 | 대상 PC에 물리 COM 없음(정상). VIRTUAL 포트는 드라이버가 동적 생성 |
| 9191 접속 안 됨 | 서비스가 관리자 권한으로 실행 중인지, `http.port` 확인 |

---

## 10. 배포용 기본 설정 (중복 TCP 포트 정리)

개발용 [`config/openvsp.json`](../config/openvsp.json)은 `vport`와 `com:COM3`
**두 포트 모두 `tcp.port=9100`을 사용하는 중복 버그**가 있어, 동시에 시작하면
`REAL` 포트가 `BindException`으로 실패한다. 배포 시에는 **각 포트의 TCP 포트를
다르게** 설정한다.

배포 권장 설정 예시:

```json
{
  "driver": {
    "devicePath": "\\\\.\\OpenVSPControl",
    "ioctlReadBufferBytes": 4096,
    "ioctlWriteChunkBytes": 4096
  },
  "http": {
    "port": 9191
  },
  "ports": [
    {
      "id": "vport:default",
      "type": "VIRTUAL",
      "comName": null,
      "serial": { "baudRate": 9600, "dataBits": 8, "stopBits": 1, "parity": "NONE", "flowControl": "NONE" },
      "tcp": { "mode": "SERVER", "host": "127.0.0.1", "port": 9100, "connectTimeoutMillis": 5000, "reconnectMillis": 3000, "socketBufferBytes": 65536 }
    },
    {
      "id": "com:COM3",
      "type": "REAL",
      "comName": "COM3",
      "serial": { "baudRate": 9600, "dataBits": 8, "stopBits": 1, "parity": "NONE", "flowControl": "NONE" },
      "tcp": { "mode": "SERVER", "host": "127.0.0.1", "port": 9101, "connectTimeoutMillis": 5000, "reconnectMillis": 3000, "socketBufferBytes": 65536 }
    }
  ]
}
```

> 핵심: VIRTUAL(9100)과 REAL(9101)의 `tcp.port`를 다르게 한다.
> 대상 PC의 실제 물리 COM 번호는 `comName`을 그에 맞게 수정한다.

---

## 11. 배포 체크리스트 (요약)

- [ ] 대상 PC: Windows 10/11 x64, 관리자 권한
- [ ] JDK 21 x64 설치 (또는 `JAVA_HOME` 설정)
- [ ] `bcdedit /set testsigning on` + 재부팅 (워터마크 확인)
- [ ] 드라이버 패키지 6개 파일 + `devcon.exe` 준비
- [ ] `pnputil /add-driver` 두 INF → `devcon install Root\OPENVSPBUS` → 재부팅
- [ ] `config/openvsp.json` TCP 포트 중복 해소 + `comName` 확인
- [ ] `target/*.jar`, `web/dist`, `config/` 동일 폴더 배치
- [ ] `run-service.ps1` 실행 → 9191 접속
- [ ] `/api/status` `protocolVersion=2` 확인
- [ ] `test-roundtrip.ps1` → `ROUND-TRIP PASS`
- [ ] (선택) `tcp-chat.ps1`/`serial-chat.ps1`로 실시간 확인
