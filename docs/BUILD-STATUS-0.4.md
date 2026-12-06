# OpenVSP 0.4.0 검증 상태

## 이 워크스페이스에서 확인된 사항

- Maven `pom.xml`이 XML로 파싱됨.
- WDK `.vcxproj`가 XML로 파싱됨.
- `config/openvsp.json`이 JSON으로 파싱되며 Win32 경로 `\\.\\OpenVSPControl`를 포함.
- C 소스 파일들의 중괄호 개수가 균형을 이룸.
- ZIP 아카이브 무결성 테스트 통과.
- `BridgeIoctl.java`가 설치된 JDK 21로 컴파일됨.

## 여기서 확인되지 않은 사항

- 전체 Maven 빌드: 이 워크스페이스에는 Maven이 설치되어 있지 않고 의존성도
  사전 로드되어 있지 않음.
- KMDF 빌드: 이 Linux 워크스페이스에는 Windows 10/11 WDK와 Visual Studio가 없음.
- INF 검증, 카탈로그 생성, 서명, 설치, PnP 열거, COM 포트 열기, Driver Verifier,
  시리얼 애플리케이션 호환성.

생성된 ZIP은 지속적인 엔지니어링을 위한 소스 코드이지, 설치 준비가 완료된 드라이버
패키지가 아닙니다. 중요한 데이터나 연결된 의료 장비가 있는 어떤 머신에 설치를
시도하기 전에 WDK 빌드와 Windows VM 테스트를 반드시 수행해야 합니다.
