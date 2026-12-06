# OpenVSP 0.7.0 개발 상태

## 이 마일스톤의 읽기 경로 변경 사항

- COM 읽기 요청이 이제 요청 컨텍스트에 `RequestedLength`와 `BytesRead`를 보존함.
- 데이터 도착 경로가 새로 수신된 바이트를 현재 출력 오프셋에 추가하고 요청 길이에
  도달하면 완료함.
- `ReadIntervalTimeout`이 바이트 간 데드라인으로 추적됨. 새로 복사된 각 바이트가
  `LastByteTime100ns`를 갱신하여 그 데드라인을 재시작함.
- `ReadTotalTimeoutMultiplier * requestedLength + ReadTotalTimeoutConstant`가 유한한
  타이머 간격을 갖는 총 데드라인으로 변환됨.
- 시간 제한 시 이미 사용 가능한 바이트를 완료 전에 복사하고, 불완전한 읽기는
  `STATUS_TIMEOUT`과 부분 바이트 수로 완료됨.
- 문서화된 `ReadIntervalTimeout == MAXULONG` 즉시 반환 계열은 바이트가 사용 가능할
  때 즉시 완료로 처리되고, 비어 있을 때는 상수 시간 제한이 대기를 제어함.
- 수동 COM 읽기 큐가 이제 타이머를 중지하고 취소된 요청을 완료하는 취소 콜백을 가짐.
- 데이터 도착, 시간 제한 dequeue/requeue, 읽기 제출이 공유 버퍼 락을 사용하여 큐
  소유권과 링 버퍼 접근을 직렬화함.

## 중요한 제약 및 검토 항목

- 여전히 소스 수준 구현 단계임. KMDF 코드는 WDK로 컴파일되거나 Windows에서 실행되지
  않았음.
- 시간 제한 경로와 큐/취소/타이머 경합은 Windows 10/11에서 Driver Verifier와
  스트레스 테스트가 필요함.
- 특수 `MAXULONG` 시간 제한 모드는 대표적인 애플리케이션 전반에서 실제 Win32
  `ReadFile` 동작과 비교가 필요함.
- 쓰기 측 총 시간 제한, 대기 쓰기 큐, 역압, TXABORT 취소는 미구현 상태로 남음.
- 읽기 요청은 출력 버퍼 길이와 `MAXULONG`으로 제한됨. 애플리케이션은 수 기가바이트
  규모의 시리얼 읽기를 발행해서는 안 됨.
- 단조 100 ns 시간 제한 계산에 `KeQueryInterruptTime`이 사용됨. 타이머 세분성과
  스케줄러 지연으로 인해 관찰된 완료가 명목 데드라인 이후에 발생할 수 있음.
- 이 빌드가 설치 또는 상용 배포 준비가 되었다고 주장하지 않음.

## 이 환경에서 수행된 검증

- 정적 시리얼 계약 검사: 15/15 통과.
- POM XML 및 WDK 프로젝트 XML 파싱 검사 통과.
- 링 버퍼 테스트는 별도로 실행되며, 결과는 릴리스 아티팩트와 함께 기록됨.
- WDK 컴파일, INF 검증, 서명, 설치, COM API 호환성, Driver Verifier, 양방향 스트레스
  테스트는 미검증 상태로 남음.

## 필요한 Windows 검증

1. Visual Studio 2022와 선택한 Windows 10/11 WDK로 Debug 및 Release x64 빌드.
2. 가능한 경우 Code Analysis / Static Driver Verifier 실행.
3. InfVerif와 Inf2Cat 실행.
4. 테스트 서명을 사용하는 일회용 Windows 10/11 VM에만 설치.
5. 정확한 길이 읽기, 부분 도착, 바이트 간 간격, 총 시간 제한 만료에 대해 `ReadFile`
   테스트.
6. `CancelIoEx`, `PurgeComm(PURGE_RXABORT)`, 핸들 닫기 취소, 동시 데이터 도착 테스트.
7. Driver Verifier와 장시간 양방향 TCP/COM 스트레스 테스트 실행.
