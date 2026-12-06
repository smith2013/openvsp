# OpenVSP 0.4.0 엔지니어링 노트

## 장치 수명 주기

INF는 내장 `Ports` 클래스에 루트 열거 `Root\\OPENVSPPORT` 장치를 선언합니다. 클래스
인스톨러가 `PortName`을 할당합니다. `OpenVspEvtDeviceAdd`는 KMDF 기능 장치를 만들고
`GUID_DEVINTERFACE_COMPORT`를 등록하며 `PortName`을 읽고 DOS 심볼릭 링크를 생성한 뒤
`SERIALCOMM` 장치 맵 항목을 기록합니다. 이 마일스톤에서 장치는 하나의 COM 엔드포인트를
지원합니다.

## 시리얼 요청 하위 집합

기본 큐는 기본 시간 제한, 보드레이트, 라인 제어, wait-mask get/set, DTR/RTS 상태
연산을 수락합니다. 이것이 장치를 완전한 serial.sys 호환으로 만들지는 않습니다. 특히
`WaitCommEvent`는 아직 구현되지 않았고 의도적으로 `STATUS_NOT_SUPPORTED`를 반환하는
`IOCTL_SERIAL_WAIT_ON_MASK`에 의존합니다.

## 서비스 쓰기 IOCTL 프로토콜 수정

`IOCTL_OPENVSP_SERVICE_WRITE`는 이제 4바이트 출력 버퍼를 요구합니다. 드라이버는
수락된 바이트 수를 그 출력 버퍼에 기록합니다. 이는 `DeviceIoControl`의
`lpBytesReturned`가 입력 버퍼에서 소비된 바이트 수가 아니라 출력 버퍼의 바이트
수이기 때문에 필요합니다. Java JNA 클라이언트도 이에 맞게 갱신되었습니다.
