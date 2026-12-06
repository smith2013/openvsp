# OpenVSP 0.9.0 다중 포트 통합 테스트 계획

이 계획은 ezVSP 유사 다중 포트 확장(버스 드라이버 + 동적 PDO + 웹 관리 UI)의
Windows 검증 절차를 다룹니다. 테스트 서명이 활성화된 일회용 VM/PC에서 수행합니다.

## 전제 조건

- `bcdedit /set testsigning on` 후 재부팅, Secure Boot 해제.
- 드라이버 스테이징·테스트 서명 완료 (`driver\scripts\stage-dev.ps1 -Configuration Release`).
- 드라이버 설치 완료 (`driver\scripts\install-dev.ps1`).
- Java 21+ 및 `mvn -DskipTests package` 성공.

## 1. 드라이버 로드 및 열거

1. 장치 관리자에서 `시스템 장치` → `OpenVSP 버스`(`Root\OPENVSPBUS`)가 나타나는지 확인.
2. 서비스 시작 전에는 자식 COM PDO가 없는지 확인.
3. `devcon status 'Root\OPENVSPBUS'` 로 정상 시작 확인.

## 2. 관리 IOCTL (제어 장치)

1. 서비스 시작 후 웹 UI `GET /api/ports`가 빈 목록 또는 config 기반 포트를 반환.
2. `POST /api/ports` → 새 COM PDO가 장치 관리자에 나타나고 `PortId`가 1씩 증가.
3. `DELETE /api/ports/{id}` → COM PDO가 사라지고 목록에서 제거.
4. 최대 포트 수(`OPENVSP_MAX_PORTS=256`) 초과 시 `STATUS_INSUFFICIENT_RESOURCES`가
   REST 400으로 변환되는지 확인.

## 3. 다중 포트 독립성

1. COM 포트 2개 생성(예: COM5, COM6)하고 각각 다른 TCP 포트로 SERVER 모드 연결.
2. 시리얼 앱 1→COM5와 앱 2→COM6에 동시에 데이터를 주고받아 교차 오염이 없는지 확인.
3. 한 포트를 삭제해도 다른 포트의 브리지가 계속 동작하는지 확인.

## 4. TCP 브리지 재연결

1. CLIENT 모드 포트를 만들고 피어를 끊은 상태에서 3초 간격 재연결 로그 확인.
2. 전송 중 TCP를 단절했다가 재연결했을 때 메모리 내 재시도 동작 확인
   (가능한 중복은 문서화된 정책과 일치).
3. SERVER 모드에서 TCP 클라이언트 접속/해제를 반복해도 COM 쪽이 정상 유지되는지 확인.

## 5. 웹 관리 UI

1. `http://localhost:8080/` 접속 → 포트 테이블 표시.
2. 포트 추가/삭제가 목록에 즉시 반영.
3. 잘못된 TCP 포트(범위 밖) 입력 시 400 오류 표시.
4. 서비스 재시작 후 `config/openvsp.json`의 `ports[]`가 재반영되는지 확인.

## 6. 권한 및 보안

1. 비관리자 프로세스에서 `\\.\OpenVSPControl` 열기 시 `Win32 error=5`(액세스 거부)
   확인.
2. 두 번째 서비스 프로세스가 제어 장치를 열면 `STATUS_ACCESS_DENIED` 확인.

## 7. 부하 및 장시간

1. 포트 2개로 최소 수 시간 양방향 부하 테스트(큐 깊이, 메모리, CPU, 데이터 무결성).
2. `Driver Verifier` 하에서 포트 생성/삭제와 데이터 전송을 경합시켜 교착·이중 완료·
   use-after-free·verifier 위반이 없는지 확인.

## 수락 기준

- 여러 COM 포트를 동적으로 생성/삭제할 수 있고 포트 간 데이터 교차 오염이 없음.
- 각 포트가 독립적인 TCP SERVER/CLIENT 브리지로 동작하며 재연결 정책을 준수함.
- 웹 UI에서 포트 목록/생성/삭제가 동작하고 오류가 JSON으로 반환됨.
- 권한 모델(단일 서비스 PID 승인, SYSTEM/Admin SDDL)이 유지됨.
- 부하/Verifier 경합에서 커널 안정성 위반이 없음.
