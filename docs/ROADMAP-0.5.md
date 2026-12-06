# OpenVSP 0.5.0 이후 로드맵

## 0.5.0 — 현재 소스 마일스톤
- RXCHAR/TXEMPTY 이벤트 래치와 `WAIT_ON_MASK` 수동 큐.
- 읽기 총 시간 제한 타이머와 Win32 즉시 읽기 특수 케이스.
- 호스트 측 링 버퍼 단위 테스트와 Windows COM 프로브 스크립트.

## 0.6.0 — 시리얼 의미 및 취소
- 증분 읽기 구현: 요청 길이, 총 시간 제한, 문자 간 시간 제한까지 누적.
- 수신된 각 바이트 후 `ReadIntervalTimeout` 재설정.
- 유한 역압과 `WriteTotalTimeoutMultiplier/Constant`를 갖춘 큐에 있는 COM 쓰기 구현.
- 대기 중인 서비스 읽기와 COM 읽기에 대한 명시적 취소 및 파일 닫기 정리 추가.
- 진실된 가상 포트 기능으로 `IOCTL_SERIAL_PURGE`, `GET_COMMSTATUS`, `GET_PROPERTIES`,
  `GET/SET_CHARS`, `GET/SET_HANDFLOW` 구현.

## 0.7.0 — 모뎀/제어 의미
- CTS/DSR/RLSD/RING에 대한 구성 가능한 가상 모뎀 라인 모델 정의.
- 구성된 가상 상태가 실제로 변경될 때만 CTS/DSR/RLSD/RING/ERR 이벤트 시그널.
- DTR/RTS 상태 조회와, 제품이 그 옵션을 노출하는 경우 TCP 세션 상태로의 문서화된
  매핑 추가.

## 릴리스 게이트
전체 WDK 빌드, InfVerif/Inf2Cat, 테스트 서명 설치, Driver Verifier, Windows 10/11
매트릭스, 취소 경합 테스트, 장시간 양방향 스트레스 테스트가 통과하기 전까지 상용
릴리스는 없습니다. 서명된 프로덕션 패키지와 검토된 업스트림 라이선스 고지 세트도
필요합니다.


## 0.6.0 완료된 하위 집합

- PURGE RXABORT/RXCLEAR/TXCLEAR 처리; TXABORT는 비동기 쓰기가 존재할 때까지 no-op.
- GET_COMMSTATUS와 GET_PROPERTIES.
- 현재 읽기 시간 제한 타이머에 대한 올바른 STATUS_TIMEOUT 완료.

## 다음: 0.7.0

- COM 읽기를 호출자의 요청 길이로 데이터를 누적하도록 재작업.
- ReadIntervalTimeout을 각 바이트 후 재시작되는 바이트 간 타이머로 구현.
- 총 쓰기 시간 제한과 TXABORT 취소를 갖춘 비동기/대기 COM 쓰기 구현.
- 취소 안전 쓰기 큐 추가 및 장치 제거 중 읽기/쓰기 취소 테스트.


## 0.8.0 후속 조치

- 대기 COM 쓰기 큐, 링 가득 참 역압, 쓰기 총 시간 제한, TXABORT, 프로세스 내 TCP
  재연결 재시도 버퍼링이 소스 수준에서 구현됨.
- 설치 또는 릴리스 전에 WDK/Windows 런타임 검증이 여전히 필수.
