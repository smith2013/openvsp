# OpenVSP 드라이버 프로덕션 서명 전환 계획

## 1. 배경 및 제약

- 현재 머신은 **Secure Boot가 켜져 있음** (`Confirm-SecureBootUEFI` = `True`).
- Secure Boot 활성 상태에서는 `bcdedit /set testsigning on`이 거부되고, 자체 서명
  (테스트 서명) 커널 드라이버도 항상 로드 거부됨.
- 실제 관측된 증상: 드라이버 패키지/장치 노드는 이미 설치되어 `COM5`로 열거되나
  문제 코드 **52 (`CM_PROB_UNSIGNED_DRIVER`)** 로 로드 실패.
- 따라서 Secure Boot를 유지하면서 실동작시키려면 **Microsoft 서명**이 반드시 필요.

## 2. 선택 경로: Microsoft Attestation Signing

WHQL/HLK 전체 인증 없이, 서명만 받는 경로. 다음과 같은 특징이 있음:

- 커널 드라이버에 **Microsoft가 서명한 카탈로그**를 부여.
- Secure Boot가 켜진 Windows 10/11에서도 로드 가능.
- HLK 테스트 통과가 필요 없음 (단, 드라이버 품질 검증은 별도).
- 신원 확인용 **EV(Extended Validation) 코드사이닝 인증서**와
  **Microsoft Partner Center 하드웨어 프로그램 계정**이 전제 조건.

```mermaid
flowchart TD
    A[EV 코드사이닝 인증서 발급] --> B[Partner Center 하드웨어 프로그램 가입]
    B --> C[INF 프로덕션 정비]
    C --> D[Release 빌드]
    D --> E[stampinf로 INF 스탬핑]
    E --> F[Inf2Cat로 카탈로그 생성]
    F --> G[제출용 cab 패키징]
    G --> H[Partner Center에 제출]
    H --> I[Microsoft 서명 카탈로그 수신]
    I --> J[최종 패키지 조립 및 설치]
    J --> K[Secure Boot 상태에서 코드 52 해소 검증]
```

## 3. 외부 사전 작업 (저장소 밖, 사용자 수행)

1. **EV 코드사이닝 인증서 발급**
   - DigiCert / GlobalSign / Sectigo 등 공인 CA에서 구매.
   - 조직명이 Partner Center 계정의 법인명과 일치해야 함.
   - 발급 시 `1.3.6.1.5.5.7.3.3` (Code Signing) EKU 필수.

2. **Microsoft Partner Center 하드웨어 프로그램 가입**
   - 비즈니스 신원 확인, D-U-N-S 번호, 법적 계약 서명.
   - EV 인증서를 계정 인증/제출 서명 수단으로 등록.

## 4. 저장소 변경 사항

### 4.1 INF 프로덕션 정비 (`driver/installer/OpenVSP.inf`)

- `Provider=%OpenVSPProvider%` → 실제 법인명(또는 EV 인증서 조직명)으로 변경.
- 개발용 주석(`Replace provider...`, `development INF`) 제거.
- `DriverVer`의 임시 값(`0.4.0.0`)은 스탬핑 과정에서 `stampinf`가 실제 날짜/버전으로
  덮어쓰므로 유지해도 무방하나, 가독성을 위해 정리.
- `CatalogFile=OpenVSP.cat` 유지 (Microsoft 서명 카탈로그 이름).

### 4.2 Attestation 제출용 패키징 스크립트 (신규)

`driver/scripts/package-submission.ps1` 신규 작성:

1. Release 빌드 (선택, `-SkipBuild` 옵션).
2. `stampinf`로 INF 스탬핑 (`$KMDFVERSION$` → 1.15, DriverVer).
3. `Inf2Cat`로 카탈로그 생성.
4. **자체 서명을 하지 않음** (기존 `stage-dev.ps1`과 분리).
5. `makecab.exe`(Windows 내장)로 INF + SYS (+ CAT) 를 `driver/submission/OpenVSP.cab`
   으로 패키징.

기존 `stage-dev.ps1`(테스트 서명 경로)는 Secure Boot가 꺼진 VM/테스트 머신용으로 유지.

### 4.3 제출 및 설치 문서화

- `docs/PRODUCTION-SIGNING.md` (또는 README 갱신) 에 제출 절차 작성:
  - Partner Center → Hardware → Driver signing → 새 제출.
  - cab 업로드 (포털 GUI 또는 Hardware API).
  - 서명된 카탈로그 다운로드.
  - 최종 패키지(INF + SYS + 서명 CAT) 조립.
  - `pnputil /add-driver` + `devcon install` 재설치.

## 5. 제출 워크플로 (정리)

1. `driver/scripts/package-submission.ps1 -Configuration Release` 실행.
2. 생성된 `driver/submission/OpenVSP.cab` 을 Partner Center에 업로드.
3. Microsoft 서명 카탈로그 다운로드.
4. 서명 카탈로그를 `driver/staging/OpenVSP.cat` 자리에 배치.
5. `driver/scripts/install-dev.ps1` 실행 (Secure Boot 켜진 상태에서 정상 로드).

## 6. 검증 기준

- `pnputil /enum-devices` 에서 문제 코드 52가 사라지고 정상 상태가 될 것.
- 장치 관리자에서 `OpenVSP Virtual Serial Port (COMx)` 이 노란 경고 없이 표시.
- `signtool verify /v /pa OpenVSP.cat` 이 Microsoft 체인으로 검증 통과.
- Java 서비스(`scripts/run-service.ps1`)가 `\\.\OpenVSPControl` 을 정상 오픈.

## 7. 비용/시간 고려 (정보)

- EV 코드사이닝 인증서: 연간 수백 달러 수준의 상용 비용 (CA별 상이).
- Attestation Signing 자체는 별도 비용 없음.
- Partner Center 하드웨어 프로그램 가입 심사는 수일~수주 소요 가능.
