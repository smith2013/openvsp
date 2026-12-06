# OpenVSP SinglePort 아키텍처

## 단일 COM + 전용 제어 장치

레거시 프로그램이 COM 엔드포인트(COM10)를 소유합니다. OpenVSP 서비스는 COM10을
열지 않습니다. 대신 KMDF 제어 장치(`\\.\\OpenVSPControl`)가 전용 IOCTL을 노출합니다.
공유 드라이버 컨텍스트는 하나의 WDF 스핀 락으로 보호되는 두 개의 비페이징 256 KiB
링 버퍼를 포함합니다.

- `AppToService`: COM `WriteFile` → 서비스 `SERVICE_READ`.
- `ServiceToApp`: 서비스 `SERVICE_WRITE` → COM `ReadFile`.

## 요청 큐

COM 장치는 병렬 읽기/쓰기 큐와 수동 대기 읽기 큐를 가집니다. 제어 장치는 병렬
IOCTL 큐와 수동 대기 서비스 읽기 큐를 가집니다. 각 수동 큐는 그 큐가 저장하는
요청과 동일한 WDFDEVICE에 속합니다. 이는 `WdfRequestForwardToIoQueue`가 서로
무관한 장치 큐 간에는 전달할 수 없기 때문에 중요합니다.

읽기에서 데이터가 없으면 해당 요청은 동일 장치의 수동 큐로 전달됩니다. 생산자는
링 락 하에서 데이터를 추가하고, 락을 해제한 뒤 관련 대기 큐를 소진(drain)합니다.
소진 루틴은 링 가용량을 확인하고 대기 요청을 꺼내 가용 바이트를 복사한 뒤 완료합니다.
경쟁 소진자가 바이트를 먼저 소비한 경우 `WdfRequestRequeue`로 요청을 다시 큐에 넣고
링을 재확인하여 유실된 깨움(wakeup)을 방지합니다.

## KMDF를 사용하는 이유

단일 COM + 별도 개방 가능 제어 장치 설계는 KMDF 전용인 `WdfControlDeviceInitAllocate`를
사용합니다. VirtualSerial2는 UMDF2입니다. 따라서 COM 데이터 경로에는 KMDF
포트/재구현이 필요하며, 원본 UMDF 샘플을 이 제어 장치 코드와 단순히 함께 컴파일할
수는 없습니다.

## 아직 미구현

이 아키텍처 문서가 완전한 가상 시리얼 PnP 스택이 존재함을 의미하지는 않습니다.
프로젝트에는 여전히 COM 장치 열거, 시리얼 클래스 등록/INF, COM 이름 할당, 시리얼
IOCTL 상태 머신, 취소/시간 제한, PnP/전원 관리, 서명된 배포 패키징이 필요합니다.


## 0.4.0 PnP 및 COM 식별

드라이버는 이제 루트 열거 KMDF `EvtDeviceAdd` 경로를 가집니다. Ports 클래스
인스톨러가 `PortName`을 제공하고, 드라이버는 COM 장치 인터페이스 GUID를 등록하고
`\DosDevices\COMn` 링크를 생성하며 `HARDWARE\DEVICEMAP\SERIALCOMM` 아래에 PDO-대-COM
매핑을 추가합니다. INF는 x64 Windows 10/11과 루트 하드웨어 ID `Root\OPENVSPPORT`를
대상으로 합니다.

Java 브리지는 `IOCTL_OPENVSP_SERVICE_READ_POLL`을 사용하며, 이는 유휴 상태일 때 0
바이트로 즉시 완료됩니다. 이를 통해 블로킹 읽기 요청이 TCP 단절 후에도 살아남아
이후 세션의 바이트를 소비하는 것을 방지합니다. `SERVICE_WRITE`는 4바이트 출력
버퍼를 통해 수락된 바이트 수를 반환합니다.
