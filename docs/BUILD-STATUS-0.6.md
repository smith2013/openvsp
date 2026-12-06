# OpenVSP 0.6.0 빌드 상태

## 이 마일스톤에서 추가된 사항

- `IOCTL_SERIAL_PURGE`가 네 가지 Windows purge 플래그를 검증함.
  - `RXABORT`는 큐에 있는 COM 읽기 요청을 소진·취소하고 해당 요청 타이머를 중지.
  - `RXCLEAR`는 서비스-대-애플리케이션(COM 수신) 링을 비움.
  - `TXCLEAR`는 애플리케이션-대-서비스(COM 송신) 링을 비움.
  - `TXABORT`는 COM 쓰기가 동기식으로 완료되고 대기 중인 COM 쓰기 큐가 없으므로
    현재 no-op.
- `IOCTL_SERIAL_GET_COMMSTATUS`가 수신/송신 링 점유율과 누적된 수신 큐 오버런
  오류를 보고함. 보고된 오류는 SERIAL_STATUS 계약에 맞춰 조회 후 지워짐.
- `IOCTL_SERIAL_GET_PROPERTIES`가 구현된 보드레이트/데이터/스톱/패리티 설정을
  보고하고, 의도적으로 모뎀 또는 하드웨어 흐름 제어 기능을 광고하지 않음.
- `IOCTL_SERIAL_SET_TIMEOUTS`가 문서화된 모호한 조합(`ReadIntervalTimeout ==
  MAXULONG` 및 `ReadTotalTimeoutConstant == MAXULONG`)을 거부함.
- 총 읽기 시간 제한 만료가 이제 0바이트 성공 완료 대신 `STATUS_TIMEOUT`으로 완료됨.
- 유한 COM 수신 링에 맞지 않는 수신 TCP 데이터는 다음 GET_COMMSTATUS 호출을 위해
  `SERIAL_ERROR_QUEUEOVERRUN`을 설정함.

## 의미적 제약 (여전히 중요)

- 읽기 엔진은 여전히 어떤 바이트든 사용 가능해지는 즉시 완료됨. 요청 읽기 길이까지
  바이트를 누적하거나, 수신된 각 바이트마다 재시작되는 문자 간 시간 제한을 구현하지
  않음.
- `WriteTotalTimeoutMultiplier`와 `WriteTotalTimeoutConstant`는 저장되지만 강제되지
  않음. 대기 중인 COM 쓰기 큐가 없으며, 송신 링이 가득 차면 `WriteFile`이 부분
  완료되거나 `STATUS_DEVICE_BUSY`로 실패할 수 있음.
- `SERIAL_PURGE_TXABORT`는 이 동기식 쓰기 설계에서 취소할 큐에 있는 COM 쓰기가
  없음. no-op으로 수락되며, 이는 완전한 Serial.sys 패리티가 아님.
- 모뎀 입력 상태, RTS/CTS, DTR/DSR 전기적 의미, XON/XOFF, 브레이크, 패리티/프레이밍
  오류 및 관련 wait 이벤트는 구현되지 않음. `GET_PROPERTIES`는 의도적으로 모뎀/
  흐름 제어 기능을 광고하지 않음.
- `GET_PROPERTIES`는 가상 RS-232 스타일 바이트 스트림을 설명함. 보드레이트/패리티/
  스톱 설정은 API 호환성을 위한 메타데이터일 뿐이며, TCP는 물리적 UART 타이밍이나
  프레이밍을 획득하지 않음.
- `SERIAL_STATUS.HoldReasons`, `EofReceived`, `WaitForImmediate`는 현재 0/false로
  유지됨.
- WDK 프로젝트, INF, 장치 PnP 수명 주기, 요청 취소, KMDF 콜백 상호작용은 이
  환경에서 Windows에서 컴파일되거나 실행되지 않았음.

## 이 환경에서 수행된 검증

- 링 버퍼 C 단위 테스트가 GCC로 컴파일되어 통과.
- 정적 소스 검사로 새 IOCTL 케이스, purge 플래그, 큐 점유 필드, 시간 제한 상태가
  존재함을 확인.
- POM XML 및 프로젝트 XML 파싱 검사 통과.
- 여기에는 Maven 실행 파일이나 Windows WDK가 없으므로 Java 패키징과 드라이버
  빌드는 미검증 상태로 남음.

## 필요한 Windows 검증

1. Visual Studio 2022와 선택한 Windows 10/11 WDK로 Debug x64 빌드.
2. 가능한 경우 Code Analysis / Static Driver Verifier 실행.
3. 스테이징된 드라이버 패키지에 InfVerif와 Inf2Cat 실행.
4. 테스트 서명이 활성화된 일회용 Windows 10/11 VM에만 설치.
5. 대기 중인 `ReadFile`로 `PurgeComm(PURGE_RXABORT | PURGE_RXCLEAR)` 검증.
6. `ClearCommError`가 큐 점유율과 큐 오버런 오류 상태를 관찰하는지 검증.
7. `GetCommProperties`가 미구현 모뎀/흐름 제어 지원을 주장하지 않는지 검증.
8. Driver Verifier와 장시간 양방향 TCP/COM 스트레스 테스트 실행.
