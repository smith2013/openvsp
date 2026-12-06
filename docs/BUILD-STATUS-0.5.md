# OpenVSP 0.5.0 빌드 상태

## 이 마일스톤에서 추가된 사항

- `IOCTL_SERIAL_SET_WAIT_MASK`, `GET_WAIT_MASK`, `WAIT_ON_MASK`가 수동 WDF 큐를 사용.
- 대기 중인 wait는 `SET_WAIT_MASK`가 도착하면 0 마스크로 완료되고, 호출자가 IRP를
  취소하면 취소됨.
- 서비스가 네트워크 바이트를 COM 수신 링에 주입하면 `SERIAL_EV_RXCHAR`가 시그널됨.
- 서비스가 COM 송신 링을 소진하면 `SERIAL_EV_TXEMPTY`가 시그널됨.
- 읽기 시간 제한 상태가 동기화됨. `ReadTotalTimeoutMultiplier * requestedLength +
  ReadTotalTimeoutConstant`가 큐에 있는 읽기를 0바이트 성공 완료로 만료시키는 데
  사용됨.
- Win32 즉시 반환 읽기 특수 케이스(`ReadIntervalTimeout == MAXULONG`, 총 승수와
  상수가 0)는 현재 바이트 또는 0으로 즉시 반환.
- 열기, 읽기 시간 제한, 쓰기, `DataReceived` 동작을 검증하는 PowerShell/.NET
  `SerialPort` 프로브가 포함됨.

## 중요한 의미적 제약

이것은 엔지니어링 마일스톤이지 프로덕션 시리얼 드라이버가 아닙니다. 현재 읽기
경로는 요청 길이 또는 전체 문자 간격 시간 제한까지 누적하지 않고, 어떤 바이트든
도착하는 즉시 대기 중인 읽기를 완료합니다. 총 시간 제한이 0인 유한
`ReadIntervalTimeout`은 독립적으로 강제되지 않으며, 이는 문자 간 시간 제한이므로
후속 증분 읽기 구현이 필요합니다. `WriteTotalTimeoutMultiplier`와
`WriteTotalTimeoutConstant`는 저장/보고되지만, 쓰기 경로가 유한 TX 링이 가득 찼을 때
여전히 `STATUS_DEVICE_BUSY`를 반환하므로 강제되지 않습니다.

`SERIAL_EV_RXCHAR`와 `SERIAL_EV_TXEMPTY`는 가상 브리지가 생성하는 유일한 wait
이벤트입니다. 모뎀 라인 전환, 패리티/프레이밍 오류, 브레이크, 링 인디케이터,
하드웨어 흐름 제어 이벤트는 구현되지 않았습니다. `IOCTL_SERIAL_GET_MODEMSTATUS`는
현재 어떤 모뎀 입력도 어서트(assert)되지 않았다고 보고합니다.

이 환경에서 소스는 WDK로 컴파일되지 않았습니다. 제품에 선택된 정확한 WDK/KMDF
버전에 대해 WDF 콜백 시그니처, 타이머/요청 수명, 큐 취소, API 가용성을 검증해야
합니다. 워크스테이션에 설치하기 전에 일회용 Windows 10/11 VM에서 InfVerif,
Inf2Cat, Driver Verifier, 테스트를 실행해야 합니다.
