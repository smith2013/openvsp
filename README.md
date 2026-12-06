# OpenVSP MultiPort 0.9.0 — Windows 10/11 개발 패키지

OpenVSP는 여러 가상 COM 포트를 TCP로 브리지하는 프로토타입입니다(솔내 시스템
ezVSP와 유사). 단일 OpenVSP.sys KMDF 드라이버가 **버스 드라이버 역할**과
**포트(펑션) 드라이버 역할**을 동시에 수행하여, 관리 IOCTL로 가상 COM 포트를
동적으로 생성/삭제합니다. Java 21+ 서비스는 제어 장치(`\\.\OpenVSPControl`)를
열어 각 COM 포트를 개별 TCP 엔드포인트(CLIENT/SERVER)에 연결하고, 웹 관리
UI(`http://localhost:8080/`)에서 포트를 관리할 수 있습니다.

## 다중 포트 관리 (0.9)

- 드라이버는 `Root\OPENVSPBUS`(버스)와 `Root\OPENVSPPORT`(자식 COM PDO) 이중
  역할을 수행하며, 관리 IOCTL(`CREATE_PORT`/`REMOVE_PORT`/`ENUM_PORTS`)로 가상
  COM 포트를 동적으로 생성/삭제합니다.
- Java 서비스는 포트별 `TcpBridge`를 `PortManager`로 관리하고, JDK 내장
  `HttpServer`로 REST API와 웹 UI를 제공합니다.
- 웹 UI에서 `http://localhost:8080/` 접속 후 포트 추가/삭제가 가능합니다.
- 자세한 설계는 [`docs/MULTI-PORT-ARCHITECTURE.md`](docs/MULTI-PORT-ARCHITECTURE.md)와
  [`plans/multi-port-management-plan.md`](plans/multi-port-management-plan.md)를,
  검증 절차는 [`tests/TEST-PLAN-0.9.md`](tests/TEST-PLAN-0.9.md)를 참고하세요.

## 프로젝트 상태

이 패키지에는 루트 열거(root-enumerated) KMDF 장치 추가 경로, COM 장치 인터페이스
및 COM 이름 등록, 유한 크기 링 버퍼 데이터 경로, 전용 서비스 제어 채널, 그리고
시리얼 IOCTL 하위 집합(시간 제한 읽기, 역압(backpressure) 쓰기, PURGE,
GET_COMMSTATUS, GET_PROPERTIES, WAIT_ON_MASK)이 포함되어 있습니다. KMDF 드라이버는
Visual Studio 18 (2026)과 Windows SDK/WDK 10.0.28000.0 조합에서 **빌드 성공**합니다.
Java 서비스는 실행 가능한 fat jar로 빌드됩니다. 다만 아직 엔지니어링 프로토타입으로,
시리얼 호환성은 불완전하며 드라이버 패키지는 테스트 서명(프로덕션 서명 아님)
상태입니다.

## 환경

- Visual Studio 18 (2026) Community — **Desktop development with C++** 워크로드와
  **Windows Driver Kit** 개별 구성 요소.
- Windows SDK + WDK 빌드 **10.0.28000.0** (서로 일치).
- Java 서비스용 JDK 21 이상 및 Maven 3.9+.

## Java 서비스 빌드

```powershell
mvn -DskipTests package
```

`target/openvsp-single-port-0.9.0.jar`가 생성됩니다.

## KMDF 드라이버 빌드

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-driver.ps1 -Configuration Release
```

출력: `driver\bin\x64\Release\OpenVSP.sys`. `Debug`와 `Release` 구성 모두 빌드됩니다.

## 드라이버 스테이징, 카탈로그 생성 및 테스트 서명

관리자 권한으로 실행합니다:

```powershell
powershell -ExecutionPolicy Bypass -File driver\scripts\stage-dev.ps1 -Configuration Release
```

이 파이프라인은 다음을 수행합니다:

1. `OpenVSP.sys`와 INF를 `driver\staging`으로 복사.
2. `stampinf`를 실행하여 INF의 `$KMDFVERSION$`(1.15)과 DriverVer 날짜/버전을 치환.
3. `Inf2Cat`을 실행하여 `OpenVSP.cat` 생성.
4. 자체 서명 코드사이닝 인증서(`CN=OpenVSP Test Cert`)를 생성하고 LocalMachine
   `Root` 및 `TrustedPublisher` 저장소에 설치.
5. `signtool`(SHA256)로 카탈로그에 서명.

## 드라이버 설치 / 제거

관리자 권한으로 실행합니다:

```powershell
# 설치 (드라이버 패키지 + 루트 열거 장치)
powershell -ExecutionPolicy Bypass -File driver\scripts\install-dev.ps1

# 제거
powershell -ExecutionPolicy Bypass -File driver\scripts\remove-dev.ps1
```

설치 스크립트는 WDK Tools 디렉터리에서 `devcon.exe`를 자동으로 찾습니다.

## 테스트 서명 활성화

테스트 서명된 커널 드라이버는 테스트 서명이 활성화된 경우에만 로드됩니다. 한 번
수행한 뒤 재부팅합니다:

```powershell
bcdedit /set testsigning on
```

Secure Boot가 켜져 있다면 UEFI에서 끄거나, attestation 서명/프로덕션 서명 패키지를
대신 사용해야 합니다.

## 브리지 서비스 실행

서비스 진입점은 [`src/main/java/com/openvsp/app/OpenVspMain.java`](src/main/java/com/openvsp/app/OpenVspMain.java:13)의
`OpenVspMain`입니다. 이 클래스는 JNA·SLF4J 같은 외부 의존성을 사용하므로
`java OpenVspMain.java`처럼 소스 파일을 단독 실행할 수 없고, **빌드된 실행 가능
jar**로 실행해야 합니다.

### 1) 실행 가능 jar 빌드 (최초 1회)

```powershell
mvn -DskipTests package
```

`target\openvsp-single-port-0.9.0.jar`가 생성됩니다.

### 2) 브리지 서비스 실행

```powershell
powershell -ExecutionPolicy Bypass -File scripts\run-service.ps1
```

제어 장치(`\\.\OpenVSPControl`) ACL이 SYSTEM/Administrators 전용이라 관리자
권한이 필요합니다. 이 스크립트는 관리자 권한이 아니면 자동으로 UAC 승격 창을
띄웁니다. 수동으로 실행하려면 PowerShell을 **관리자 권한으로 실행**한 뒤 위
명령을 입력합니다.

이 스크립트는 `java.exe`를 PATH 또는 `JAVA_HOME`에서 찾아 다음 명령을 실행합니다.

```powershell
java --enable-native-access=ALL-UNNAMED -jar target\openvsp-single-port-0.9.0.jar config\openvsp.json
```

`--enable-native-access=ALL-UNNAMED`는 JNA의 네이티브 접근 경고를 방지하기 위한
옵션입니다.

### 3) 설정 및 다중 포트 데이터 왕복 테스트

`config\openvsp.json`의 `ports[]` 배열로 시작 시 생성할 포트와 TCP
`CLIENT`/`SERVER` 모드를 지정합니다. 서비스가 뜨면 웹 관리 UI에서도 포트를
동적으로 추가/삭제할 수 있습니다.

- 브라우저에서 `http://localhost:8080/` 접속 → 포트 목록 확인 및 추가/삭제.
- `SERVER` 모드: 지정 TCP 포트에서 수신 대기합니다. TCP 클라이언트를 해당 COM
  포트에 연결하면 시리얼 ↔ TCP 왕복 테스트를 할 수 있습니다.
- `CLIENT` 모드: 지정 호스트/포트로 연결을 시도합니다. 아직 피어가 없으면
  `reconnectMillis`(기본 3000) 간격으로 `Connection refused` 로그를 남기며
  재연결을 기다립니다. 이는 정상 동작입니다.

제어 장치 ACL이 SYSTEM/Administrators 전용이므로 관리자 권한 또는 LocalSystem으로
실행합니다.

### 참고: 소스에서 직접 실행

jar 없이 소스에서 돌리려면 저장소 루트 기준으로 Maven exec 플러그인을 사용할 수
있습니다.

```powershell
mvn exec:java -Dexec.mainClass="com.openvsp.app.OpenVspMain"
```

## 중요 사항

- TCP는 바이트 스트림입니다. 애플리케이션의 쓰기 경계는 보존되지 않습니다.
- 링 버퍼는 각각 256 KiB로 제한됩니다. 버퍼가 가득 차면 쓰기 연산이 부분적으로
  완료되거나 `STATUS_DEVICE_BUSY`를 반환할 수 있으므로 호출자는 재시도해야 합니다.
- 상용 배포 전에는 Microsoft 샘플 라이선스를 검토하고 파생 코드에 대한 고지를
  보존하며, 드라이버 보안/호환성 테스트를 완료하고 프로덕션 인증서로 드라이버
  패키지에 서명해야 합니다.

## Windows에서 VS Code 사용

이 폴더를 VS Code에서 직접 엽니다. 권장 확장 프로그램은 `.vscode\extensions.json`에
나열되어 있습니다. Java 빌드, KMDF Debug/Release 빌드, 호스트 측 테스트에는
`터미널 > 작업 실행`을 사용합니다.
