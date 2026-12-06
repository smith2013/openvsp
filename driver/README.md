# OpenVSP KMDF 드라이버 통합 — 0.8.0

이 드라이버는 루트 열거 KMDF 장치 진입 경로, COM 장치 인터페이스 등록, 동적
`PortName` 조회, `\\DosDevices\\COMn` 심볼릭 링크 생성, `SERIALCOMM` 장치 맵 항목,
개발용 INF, 그리고 VS 18 (2026) / WDK 28000 프로젝트를 구현합니다.

## 파일 구성

- `driver.c`: DriverEntry, 공유 컨텍스트 설정, KMDF EvtDeviceAdd.
- `openvsp_comidentity.c`: `GUID_DEVINTERFACE_COMPORT`, PortName 조회, COM 심볼릭
  링크, SERIALCOMM 맵 등록/제거.
- `openvsp_control.c`: 서비스 읽기/쓰기 IOCTL 채널을 갖춘 전용
  `\Device\OpenVSPControl` 제어 장치.
- `openvsp_datapath.c` / `openvsp_ring.c`: 유한 크기 링 버퍼 데이터 경로와 수동
  큐 쓰기 역압(backpressure).
- `openvsp_serial_ioctl.c`: 시리얼 IOCTL 하위 집합(시간 제한, 보드레이트, 라인
  제어, wait-mask, PURGE, COMMSTATUS, PROPERTIES).
- `installer/OpenVSP.inf`: 루트 열거 `Root\OPENVSPPORT` Ports 클래스 INF.
- `project/OpenVSPDriver.sln` / `.vcxproj`: x64 KMDF WDK 프로젝트.
- `scripts/install-dev.ps1` / `remove-dev.ps1` / `stage-dev.ps1`: WDK 도구를 사용한
  개발용 설치/제거/스테이징.

## 빌드

**Desktop development with C++** 워크로드와 **Windows Driver Kit** 개별 구성 요소,
그리고 일치하는 Windows SDK/WDK 빌드(10.0.28000.0)를 포함한 Visual Studio 18
(2026)이 필요합니다. 저장소 루트에서 실행합니다:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-driver.ps1 -Configuration Release
```

출력: `driver\bin\x64\Release\OpenVSP.sys`.

## 스테이징, 카탈로그 생성 및 테스트 서명

관리자 권한으로 실행합니다:

```powershell
powershell -ExecutionPolicy Bypass -File driver\scripts\stage-dev.ps1 -Configuration Release
```

INF 스탬핑(`$KMDFVERSION$` → 1.15), `Inf2Cat`을 통한 `OpenVSP.cat` 생성, 자체 서명
코드사이닝 인증서 생성·설치, 그리고 카탈로그 서명을 수행합니다.

## 개발용 설치

테스트 서명이 활성화된 일회용 Windows 10/11 VM 또는 테스트 머신을 사용합니다:

```powershell
bcdedit /set testsigning on   # 그런 다음 재부팅
```

그런 다음 관리자 권한으로 실행합니다:

```powershell
powershell -ExecutionPolicy Bypass -File driver\scripts\install-dev.ps1
```

스크립트는 `pnputil`로 패키지를 추가하고 `devcon install`로 루트 열거 장치를
생성합니다. Java 서비스를 실행하기 전에 장치 관리자 > 포트(COM & LPT),
`HKLM\HARDWARE\DEVICEMAP\SERIALCOMM`, `\\.\COMn` 열기/닫기를 확인합니다.

제거하려면:

```powershell
powershell -ExecutionPolicy Bypass -File driver\scripts\remove-dev.ps1
```

## 지원 범위 / 제약 사항

아직 엔지니어링 프로토타입이며 프로덕션 시리얼 드라이버가 아닙니다. 시리얼 IOCTL
핸들러는 제한된 상태 하위 집합만 구현하며, 모뎀 입력 상태는 항상 0이고 DTR/RTS는
상태 전용입니다. 핸드플로우, 브레이크, immediate-char, 큐 크기, 취소, 전원 전환,
견고한 제거 처리는 완성되지 않았습니다. 임의의 시리얼 애플리케이션과의 호환성을
아직 주장하지 마십시오.

완전한 제품에는 여전히 Code Analysis/SDV, Driver Verifier, HLK/WHCP, 프로덕션 서명
패키지 테스트, 그리고 시리얼 애플리케이션 호환성 테스트가 필요합니다.
