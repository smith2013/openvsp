# OpenVSP 0.8.0 테스트 계획

## 호스트 측 검사

- `python tests/check-serial-contract.py`
- `sh tests/run-ring-test.sh` (GCC/Clang 환경)
- `pom.xml`, `.vscode/*.json`, `driver/project/OpenVSPDriver.vcxproj` 파싱

## Windows 10/11 + WDK 검사

1. 일치하는 Windows SDK/WDK로 `Debug|x64` 및 `Release|x64` 빌드.
2. Code Analysis 및 사용 가능한 Static Driver Verifier 검사 실행.
3. INF/패키지 출력에 대해 InfVerif와 Inf2Cat 실행.
4. 일회용 VM에만 설치. COM 포트 열거와 `\\.\OpenVSPControl` 접근 확인.
5. AppToService(256 KiB)를 채우고, 다음 COM 쓰기가 busy 실패 대신 대기 상태로
   유지되는지 확인.
6. 블로킹 SERVICE_READ와 SERVICE_READ_POLL 둘 다로 데이터를 소진하고, 대기 쓰기가
   FIFO로 완료되는지 확인.
7. 0이 아닌 쓰기 시간 제한 값을 구성하고 시간 제한 상태/바이트 수 동작 확인.
8. 큐에 있는 쓰기에 대해 `CancelIoEx`와 `PurgeComm(PURGE_TXABORT)` 실행.
9. `PURGE_TXCLEAR`가 링 용량을 확보하고 가장 오래된 대기 쓰기가 완료되도록 하는지
   확인.
10. Driver Verifier 하에서 취소, 시간 제한, 서비스 읽기, 장치 닫기, 큐 소진을 경합
    테스트.
11. COM-대-TCP 데이터가 전송 중일 때 TCP를 단절/재연결하고, 재시도 동작을 확인하며
    모호한 단절 이후 가능한 중복을 문서화.
12. 최소 수 시간 동안 양방향 부하 테스트를 실행하고 큐 깊이, 메모리, CPU, 데이터
    무결성을 검사.

## 수락 기준

- AppToService가 일시적으로 가득 찼다는 이유만으로 `STATUS_DEVICE_BUSY`가 반환되지
  않음.
- 충분한 링 용량이 확보되면 대기 쓰기가 FIFO 순서로 완료됨.
- 시간 초과/취소된 쓰기가 요청 완료 후 AppToService에 진입하지 않음.
- `TXABORT`가 큐에 있는 쓰기를 취소하고, `TXCLEAR`가 이미 링에 수용된 바이트를 비움.
- 교착 상태, 이중 완료, use-after-free, verifier 위반이 없음.
- TCP 재연결 동작이 문서화된 메모리 내 재시도 / 가능한 중복 정책과 일치함.
