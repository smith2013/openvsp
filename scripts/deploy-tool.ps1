#Requires -Version 5.1
<#
  OpenVSP-SinglePort 0.9.0 배포 유틸리티 (GUI)
  ---------------------------------------------------------------
  "빌드 PC"와 "설치 PC" 두 역할의 모든 작업을 하나의 화면에서 수행한다.

  빌드 PC  : 소스 → 서비스/UI/드라이버 빌드 → 스테이징·서명 → 배포 패키지 생성
  설치 PC  : 환경 조사 → JDK 21 설치 → 테스트 서명 → 드라이버 설치 → 서비스 실행 → 검증

  실행 (관리자 권한 필요, 없으면 자동 재실행):
      powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy-tool.ps1
#>
param(
    # GUI를 띄우지 않고 XAML 파싱 + 이벤트 연결 + 환경 조사까지만 검증 후 종료한다.
    [switch]$SmokeTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# 0. 자체 승격 (드라이버 설치/테스트 서명에 관리자 권한 필수)
# ---------------------------------------------------------------------------
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    $extra = if ($SmokeTest) { @('-SmokeTest') } else { @() }
    Start-Process -FilePath 'powershell.exe' -Verb RunAs -Wait `
        -ArgumentList (@('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"") + $extra)
    exit
}

# ---------------------------------------------------------------------------
# 1. WPF 어셈블리 로드
# ---------------------------------------------------------------------------
Add-Type -AssemblyName PresentationFramework
Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName WindowsBase
Add-Type -AssemblyName System.Xaml

$script:root = Split-Path -Parent $PSScriptRoot   # 프로젝트 루트

# ---------------------------------------------------------------------------
# 2. XAML (UI 정의)
# ---------------------------------------------------------------------------
[xml]$xaml = @'
<Window
    xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
    xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
    Title="OpenVSP 배포 도구 0.9.0" Width="1000" Height="740"
    WindowStartupLocation="CenterScreen" FontSize="13">
  <DockPanel Margin="10">
    <!-- 상단: 역할 선택 -->
    <Border DockPanel.Dock="Top" BorderBrush="#CCCCCC" BorderThickness="1" Padding="10" Margin="0,0,0,8">
      <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
        <TextBlock Text="작업 모드 : " FontWeight="Bold" VerticalAlignment="Center"/>
        <RadioButton x:Name="ModeBuild" Content="① 빌드 PC — 패키지 만들기" IsChecked="True"
                     GroupName="Mode" Margin="0,0,20,0" VerticalAlignment="Center" FontSize="14"/>
        <RadioButton x:Name="ModeInstall" Content="② 설치 PC — 설치·실행"
                     GroupName="Mode" Margin="0,0,20,0" VerticalAlignment="Center" FontSize="14"/>
        <Button x:Name="RefreshBtn" Content="환경 다시 조사" Padding="12,4"/>
      </StackPanel>
    </Border>

    <!-- 하단: 로그 -->
    <Border DockPanel.Dock="Bottom" BorderBrush="#CCCCCC" BorderThickness="1" Margin="0,8,0,0">
      <Grid>
        <Grid.RowDefinitions>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="*"/>
        </Grid.RowDefinitions>
        <TextBlock Grid.Row="0" Text="실행 로그" FontWeight="Bold" Margin="8,6,8,4"/>
        <TextBox Grid.Row="1" x:Name="LogBox" IsReadOnly="True" TextWrapping="Wrap"
                 VerticalScrollBarVisibility="Auto" FontFamily="Consolas" FontSize="12"
                 Margin="8,0,8,8" Background="#1E1E1E" Foreground="#DCDCDC"/>
      </Grid>
    </Border>

    <!-- 좌측: 환경 조사 -->
    <Border DockPanel.Dock="Left" BorderBrush="#CCCCCC" BorderThickness="1" Width="470" Margin="0,0,8,0">
      <Grid>
        <Grid.RowDefinitions>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="*"/>
        </Grid.RowDefinitions>
        <TextBlock Grid.Row="0" Text="PC 환경 조사 (자동)" FontWeight="Bold" Margin="8,6,8,4"/>
        <DataGrid Grid.Row="1" x:Name="EnvGrid" AutoGenerateColumns="False" IsReadOnly="True"
                  HeadersVisibility="Column" CanUserAddRows="False" CanUserResizeRows="False"
                  GridLinesVisibility="Horizontal" BorderThickness="0" Margin="4,0,4,4">
          <DataGrid.Columns>
            <DataGridTextColumn Header="항목" Binding="{Binding Name}" Width="150"/>
            <DataGridTextColumn Header="상태" Binding="{Binding Status}" Width="80"/>
            <DataGridTextColumn Header="상세" Binding="{Binding Detail}" Width="*"/>
          </DataGrid.Columns>
        </DataGrid>
      </Grid>
    </Border>

    <!-- 우측: 액션 -->
    <ScrollViewer VerticalScrollBarVisibility="Auto">
      <StackPanel Margin="4">
        <!-- 빌드 PC 액션 -->
        <StackPanel x:Name="BuildPanel">
          <TextBlock Text="빌드 PC — 소스에서 배포 패키지 생성" FontWeight="Bold" FontSize="15" Margin="0,0,0,6"/>
          <TextBlock Text="요구: Maven + Node/npm + Visual Studio C++/WDK" Foreground="#666666" Margin="0,0,0,8" TextWrapping="Wrap"/>
          <Button x:Name="BuildAllBtn" Content="▶ 전체 빌드 (서비스 → UI → 드라이버 → 스테이징)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="BuildJavaBtn" Content="1. Java 서비스 빌드  (mvn clean package)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="BuildUiBtn"   Content="2. 관리 UI 빌드  (npm run build → web/dist)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="BuildDrvBtn"  Content="3. 드라이버 빌드  (Release)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="StageBtn"     Content="4. 드라이버 스테이징 + 카탈로그 + 테스트 서명" Padding="10,6" Margin="0,0,0,6"/>
          <Separator Margin="0,10,0,10"/>
          <Button x:Name="PackageBtn"   Content="5. 배포 패키지 생성  (openvsp-deploy 폴더)" Padding="10,6" Margin="0,0,0,6" FontWeight="Bold"/>
        </StackPanel>

        <!-- 설치 PC 액션 -->
        <StackPanel x:Name="InstallPanel" Visibility="Collapsed">
          <TextBlock Text="설치 PC — 배포 패키지를 받아 설치·실행" FontWeight="Bold" FontSize="15" Margin="0,0,0,6"/>
          <TextBlock Text="배포 패키지(openvsp-deploy)가 이 PC의 어딘가에 있어야 합니다." Foreground="#666666" Margin="0,0,0,8" TextWrapping="Wrap"/>
          <Button x:Name="InstallJdkBtn"  Content="1. JDK 21 설치  (winget — Temurin 21)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="EnableTsBtn"    Content="2. 테스트 서명 활성화  (bcdedit — 재부팅 필요)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="InstallDrvBtn"  Content="3. 드라이버 설치  (pnputil + devcon)" Padding="10,6" Margin="0,0,0,6"/>
          <Button x:Name="RunSvcBtn"      Content="4. 서비스 실행  (새 콘솔 창에서 계속 실행)" Padding="10,6" Margin="0,0,0,6"/>
          <Separator Margin="0,10,0,10"/>
          <Button x:Name="VerifyBtn"      Content="5. 동작 검증  (API 상태 + 왕복 테스트)" Padding="10,6" Margin="0,0,0,6" FontWeight="Bold"/>
          <TextBlock Text="※ 2번(테스트 서명) 후에는 반드시 재부팅이 필요합니다." Foreground="#C00000" Margin="0,8,0,0" TextWrapping="Wrap"/>
        </StackPanel>
      </StackPanel>
    </ScrollViewer>
  </DockPanel>
</Window>
'@

$reader = New-Object System.Xml.XmlNodeReader $xaml
$window = [Windows.Markup.XamlReader]::Load($reader)

# 컨트롤 참조
$LogBox      = $window.FindName('LogBox')
$EnvGrid     = $window.FindName('EnvGrid')
$BuildPanel  = $window.FindName('BuildPanel')
$InstallPanel= $window.FindName('InstallPanel')

function Get-Ctrl([string]$name) { return $window.FindName($name) }

# ---------------------------------------------------------------------------
# 3. 로그 / 환경 조사 도우미
# ---------------------------------------------------------------------------
function Append-Log([string]$text) {
    $LogBox.Dispatcher.Invoke([Action]{
        $LogBox.AppendText($text + "`r`n")
        $LogBox.ScrollToEnd()
    })
}

function Find-Java21 {
    $found = @()
    $roots = @('C:\Program Files\Eclipse Adoptium', 'C:\Program Files\Java',
               'C:\Program Files\Microsoft', 'C:\Program Files\Zulu',
               'C:\Program Files\Amazon Corretto')
    foreach ($r in $roots) {
        if (Test-Path $r) {
            Get-ChildItem $r -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -match '(?i)(jdk|temurin|zulu|corretto).*21|^21' } |
                ForEach-Object { $found += (Join-Path $_.FullName 'bin\java.exe') }
        }
    }
    if ($env:JAVA_HOME) { $found += (Join-Path $env:JAVA_HOME 'bin\java.exe') }
    # PATH에서 '21' 포함 java 버전 확인 (늦게 붙임)
    $onPath = (Get-Command java.exe -ErrorAction SilentlyContinue).Source
    if ($onPath) { $found += $onPath }
    $found = $found | Where-Object { Test-Path $_ } | Select-Object -Unique
    return $found
}

function Find-Devcon {
    $toolsRoot = 'C:\Program Files (x86)\Windows Kits\10\Tools'
    if (Test-Path $toolsRoot) {
        $d = Get-ChildItem $toolsRoot -Recurse -Filter 'devcon.exe' -ErrorAction SilentlyContinue |
             Where-Object { $_.FullName -match 'x64' } | Select-Object -First 1
        if ($d) { return $d.FullName }
    }
    return $null
}

function Test-TestSigning {
    try {
        $bcd = & bcdedit.exe /enum '{current}' 2>&1 | Out-String
        if ($bcd -match '(?im)^\s*testsigning\s+Yes\s*$') { return '활성화' }
        return '꺼짐'
    } catch { return '확인불가' }
}

function Test-DriverInstalled {
    try {
        $d = & pnputil.exe /enum-drivers 2>&1 | Out-String
        if ($d -match 'OPENVSP') { return '설치됨' }
        return '미설치'
    } catch { return '확인불가' }
}

function Test-ServiceAlive {
    try {
        $r = Invoke-WebRequest -Uri 'http://127.0.0.1:9191/api/status' -TimeoutSec 3 -UseBasicParsing
        return ('응답 ' + $r.StatusCode)
    } catch { return '미실행' }
}

function New-EnvItem([string]$Name, [string]$Status, [string]$Detail) {
    [pscustomobject]@{ Name = $Name; Status = $Status; Detail = $Detail }
}

function Update-Environment {
    $LogBox.Dispatcher.Invoke([Action]{
        $items = New-Object System.Collections.Generic.List[object]
        $os = Get-CimInstance Win32_OperatingSystem
        $items.Add((New-EnvItem '운영체제' 'OK' "$($os.Caption) · $($os.OSArchitecture)"))

        $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
        $items.Add((New-EnvItem '관리자 권한' $(if ($admin) { 'OK' } else { '필요' }) $(if ($admin) { '관리자로 실행 중' } else { '재실행 필요' })))

        $ts = Test-TestSigning
        $items.Add((New-EnvItem '테스트 서명' $(if ($ts -eq '활성화') { 'OK' } else { '꺼짐' }) $(if ($ts -eq '활성화') { 'testsigning Yes' } else { 'bcdedit /set testsigning on 필요' })))

        $jdk = @(Find-Java21)
        $items.Add((New-EnvItem 'JDK 21' $(if ($jdk.Count) { 'OK' } else { '없음' }) $(if ($jdk.Count) { $jdk[0] } else { 'winget 설치 가능' })))

        $devcon = Find-Devcon
        $items.Add((New-EnvItem 'devcon.exe' $(if ($devcon) { 'OK' } else { '없음' }) $(if ($devcon) { $devcon } else { '배포 패키지 동봉 예정' })))

        $wdk = Test-Path 'C:\Program Files (x86)\Windows Kits\10\bin'
        $items.Add((New-EnvItem 'WDK (빌드용)' $(if ($wdk) { 'OK' } else { '없음' }) '드라이버 빌드/스테이징에 필요'))

        $mvn = Get-Command mvn -ErrorAction SilentlyContinue
        $items.Add((New-EnvItem 'Maven (빌드용)' $(if ($mvn) { 'OK' } else { '없음' }) $(if ($mvn) { $mvn.Source } else { 'Java 서비스 빌드에 필요' })))

        $node = Get-Command node -ErrorAction SilentlyContinue
        $items.Add((New-EnvItem 'Node.js (빌드용)' $(if ($node) { 'OK' } else { '없음' }) $(if ($node) { $node.Source } else { 'UI 빌드에 필요' })))

        $wg = Get-Command winget -ErrorAction SilentlyContinue
        $items.Add((New-EnvItem 'winget' $(if ($wg) { 'OK' } else { '없음' }) $(if ($wg) { $wg.Source } else { 'JDK 자동 설치 불가' })))

        $items.Add((New-EnvItem '드라이버 설치' $(if ((Test-DriverInstalled) -eq '설치됨') { 'OK' } else { '미설치' }) 'pnputil /enum-drivers 기준'))

        $items.Add((New-EnvItem '서비스(9191)' $(if ((Test-ServiceAlive) -like '응답*') { 'OK' } else { '미실행' }) (Test-ServiceAlive)))

        $EnvGrid.ItemsSource = $items
    })
}

# ---------------------------------------------------------------------------
# 4. 프로세스 액션 실행 (백그라운드 대기 + 로그 수집)
# ---------------------------------------------------------------------------
function Invoke-ProcessAction([string]$Title, [string]$FilePath, [string]$Arguments) {
    Append-Log ("=== $Title 시작 ===")
    $outFile = Join-Path $env:TEMP ("openvsp-" + [guid]::NewGuid() + ".out.log")
    $errFile = Join-Path $env:TEMP ("openvsp-" + [guid]::NewGuid() + ".err.log")
    try {
        $proc = Start-Process -FilePath $FilePath -ArgumentList $Arguments `
            -RedirectStandardOutput $outFile -RedirectStandardError $errFile `
            -PassThru -WindowStyle Hidden -WorkingDirectory $script:root
    } catch {
        Append-Log ("실행 실패: " + $_.Exception.Message)
        return
    }
    # 별도 스레드에서 종료 대기 후 로그 표시 (UI 프리징 방지)
    $waiter = [System.Threading.Thread]::new([System.Threading.ThreadStart]{
        $proc.WaitForExit()
        $code = $proc.ExitCode
        $log = (Get-Content $outFile -Raw -ErrorAction SilentlyContinue)
        $err = (Get-Content $errFile -Raw -ErrorAction SilentlyContinue)
        $LogBox.Dispatcher.Invoke([Action]{
            if ($log) { Append-Log $log }
            if ($err) { Append-Log ("[오류] " + $err) }
            if ($code -eq 0) { Append-Log ("=== $Title 완료 (exit 0) ===") }
            else             { Append-Log ("=== $Title 실패 (exit $code) ===") }
            Update-Environment
        })
    })
    $waiter.IsBackground = $true
    $waiter.Start()
}

# ---------------------------------------------------------------------------
# 5. 빌드 PC 액션
# ---------------------------------------------------------------------------
function Invoke-FullBuild {
    $tmp = Join-Path $env:TEMP 'openvsp-fullbuild.ps1'
    $script = @'
$ErrorActionPreference = 'Stop'
$root = '__ROOT__'
Write-Host '== [1/4] Java 서비스 빌드 (mvn clean package) =='
cmd /c mvn -f "$root\pom.xml" clean package
if ($LASTEXITCODE -ne 0) { Write-Host "Java 빌드 실패"; exit $LASTEXITCODE }
Write-Host '== [2/4] 관리 UI 빌드 (build-ui.ps1) =='
powershell -NoProfile -ExecutionPolicy Bypass -File "$root\scripts\build-ui.ps1"
if ($LASTEXITCODE -ne 0) { Write-Host "UI 빌드 실패"; exit $LASTEXITCODE }
Write-Host '== [3/4] 드라이버 빌드 (Release) =='
powershell -NoProfile -ExecutionPolicy Bypass -File "$root\scripts\build-driver.ps1" -Configuration Release
if ($LASTEXITCODE -ne 0) { Write-Host "드라이버 빌드 실패"; exit $LASTEXITCODE }
Write-Host '== [4/4] 드라이버 스테이징 + 서명 (stage-dev.ps1) =='
powershell -NoProfile -ExecutionPolicy Bypass -File "$root\driver\scripts\stage-dev.ps1" -Configuration Release
if ($LASTEXITCODE -ne 0) { Write-Host "스테이징 실패"; exit $LASTEXITCODE }
Write-Host '== 전체 빌드 완료 =='
'@
    $script = $script.Replace('__ROOT__', $script:root)
    Set-Content -Path $tmp -Value $script -Encoding UTF8
    Invoke-ProcessAction '전체 빌드' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$tmp`""
}

function Invoke-CreatePackage {
    Append-Log '=== 배포 패키지 생성 시작 ==='
    $deploy = Join-Path $script:root 'openvsp-deploy'
    try {
        if (-not (Test-Path "$script:root\driver\staging\OpenVSP.sys")) {
            throw '드라이버 스테이징 산출물이 없습니다. 먼저 4번(스테이징)을 실행하세요.'
        }
        if (-not (Test-Path "$script:root\target\openvsp-single-port-0.9.0.jar")) {
            throw '서비스 jar가 없습니다. 먼저 1번(Java 빌드)을 실행하세요.'
        }
        if (-not (Test-Path "$script:root\web\dist")) {
            throw 'web/dist가 없습니다. 먼저 2번(UI 빌드)을 실행하세요.'
        }

        if (Test-Path $deploy) { Remove-Item $deploy -Recurse -Force }
        New-Item -ItemType Directory -Force $deploy | Out-Null

        # 드라이버 패키지 (staging 6개 파일)
        Copy-Item "$script:root\driver\staging\*" $deploy -Force
        Append-Log '  복사: 드라이버 패키지 (OpenVSP.sys, INF x2, CAT x2, CER)'

        # 서비스 jar
        Copy-Item "$script:root\target\openvsp-single-port-0.9.0.jar" (Join-Path $deploy 'openvsp-single-port-0.9.0.jar') -Force
        Append-Log '  복사: openvsp-single-port-0.9.0.jar'

        # web/dist
        New-Item -ItemType Directory -Force (Join-Path $deploy 'web') | Out-Null
        Copy-Item "$script:root\web\dist" (Join-Path $deploy 'web\dist') -Recurse -Force
        Append-Log '  복사: web/dist'

        # config
        New-Item -ItemType Directory -Force (Join-Path $deploy 'config') | Out-Null
        Copy-Item "$script:root\config\openvsp.json" (Join-Path $deploy 'config\openvsp.json') -Force
        Append-Log '  복사: config/openvsp.json'

        # tools + devcon 동봉
        New-Item -ItemType Directory -Force (Join-Path $deploy 'tools') | Out-Null
        Copy-Item "$script:root\tools\test-roundtrip.ps1" (Join-Path $deploy 'tools') -Force
        Copy-Item "$script:root\tools\tcp-chat.ps1" (Join-Path $deploy 'tools') -Force
        Copy-Item "$script:root\tools\serial-chat.ps1" (Join-Path $deploy 'tools') -Force
        $devcon = Find-Devcon
        if ($devcon) {
            Copy-Item $devcon (Join-Path $deploy 'tools\devcon.exe') -Force
            Append-Log "  복사: tools/devcon.exe (from $devcon)"
        } else {
            Append-Log '  경고: devcon.exe를 찾지 못해 동봉하지 못했습니다.'
        }

        # 자동 생성 스크립트
        Write-DeployScripts $deploy

        Append-Log ('=== 배포 패키지 생성 완료: ' + $deploy + ' ===')
    } catch {
        Append-Log ('오류: ' + $_.Exception.Message)
    }
}

function Write-DeployScripts([string]$deploy) {
    # install-driver.ps1
    @'
$ErrorActionPreference = 'Stop'
$stage = $PSScriptRoot
$busInf  = Join-Path $stage 'OpenVSP.inf'
$portInf = Join-Path $stage 'OpenVSPPort.inf'
$devcon  = Join-Path $stage 'tools\devcon.exe'
if (-not (Test-Path $devcon)) { throw "devcon.exe not found: $devcon" }

pnputil.exe /add-driver $busInf
if ($LASTEXITCODE -ne 0) { throw "pnputil failed on OpenVSP.inf: $LASTEXITCODE" }
pnputil.exe /add-driver $portInf
if ($LASTEXITCODE -ne 0) { throw "pnputil failed on OpenVSPPort.inf: $LASTEXITCODE" }
& $devcon install $busInf 'Root\OPENVSPBUS'
if ($LASTEXITCODE -ne 0) { throw "devcon install failed: $LASTEXITCODE" }
Write-Host '드라이버 설치 완료. 재부팅 후 run-service.ps1 을 실행하세요.'
'@ | Set-Content (Join-Path $deploy 'install-driver.ps1') -Encoding UTF8

    # remove-driver.ps1
    @'
$ErrorActionPreference = 'Continue'
$stage = $PSScriptRoot
$devcon = Join-Path $stage 'tools\devcon.exe'
if (Test-Path $devcon) {
    & $devcon remove 'Root\OPENVSPPORT' | Out-Host
    & $devcon remove 'Root\OPENVSPBUS'  | Out-Host
} else {
    Write-Host 'devcon.exe 없음 — devcon remove 생략'
}
$oemInfs = Get-ChildItem 'C:\WINDOWS\INF\oem*.inf' -ErrorAction SilentlyContinue |
    Where-Object { Select-String -Path $_.FullName -Pattern 'OPENVSP' -Quiet }
foreach ($inf in $oemInfs) {
    & pnputil.exe /delete-driver $inf.Name /force | Out-Host
}
Write-Host 'OpenVSP 장치/패키지 제거 완료.'
'@ | Set-Content (Join-Path $deploy 'remove-driver.ps1') -Encoding UTF8

    # run-service.ps1 (jar/ config/ web/ 가 루트에 위치)
    @'
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$jar = Join-Path $root 'openvsp-single-port-0.9.0.jar'
$cfg = Join-Path $root 'config\openvsp.json'
if (-not (Test-Path $jar)) { throw "jar not found: $jar" }
if (-not (Test-Path $cfg)) { throw "config not found: $cfg" }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    $proc = Start-Process powershell.exe -Verb RunAs -Wait -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',"`"$PSCommandPath`"")
    exit $proc.ExitCode
}

$jdk = @(
    (Get-ChildItem 'C:\Program Files\Eclipse Adoptium' -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match 'jdk-21' } | Sort-Object Name -Descending | Select-Object -First 1)
) | Where-Object { $_ } | ForEach-Object { Join-Path $_.FullName 'bin\java.exe' } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $jdk -and $env:JAVA_HOME) { $jdk = Join-Path $env:JAVA_HOME 'bin\java.exe' }
if (-not $jdk -or -not (Test-Path $jdk)) {
    $c = (Get-Command java.exe -ErrorAction SilentlyContinue).Source
    if ($c) { $jdk = $c } else { throw 'JDK 21 not found. Run install-driver.ps1' }
}
Set-Location $root
& $jdk --enable-native-access=ALL-UNNAMED -jar $jar $cfg
'@ | Set-Content (Join-Path $deploy 'run-service.ps1') -Encoding UTF8
}

# ---------------------------------------------------------------------------
# 6. 설치 PC 액션
# ---------------------------------------------------------------------------
function Invoke-InstallJdk {
    Invoke-ProcessAction 'JDK 21 설치' 'winget.exe' 'install --id EclipseAdoptium.Temurin.21.JDK -e --accept-source-agreements --accept-package-agreements --silent'
}

function Invoke-EnableTestSigning {
    Invoke-ProcessAction '테스트 서명 활성화' 'bcdedit.exe' '/set testsigning on'
}

function Invoke-InstallDriver {
    $deploy = Find-DeployFolder
    if (-not $deploy) { Append-Log '배포 폴더를 찾지 못했습니다. openvsp-deploy 폴더 경로를 확인하세요.'; return }
    $script = Join-Path $deploy 'install-driver.ps1'
    if (-not (Test-Path $script)) { Append-Log "install-driver.ps1 이 없습니다: $script"; return }
    Invoke-ProcessAction '드라이버 설치' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$script`""
}

function Find-DeployFolder {
    $candidates = @(
        (Join-Path $script:root 'openvsp-deploy'),
        (Join-Path (Split-Path -Parent $script:root) 'openvsp-deploy')
    )
    foreach ($c in $candidates) { if (Test-Path (Join-Path $c 'OpenVSP.inf')) { return $c } }
    return $null
}

function Invoke-RunService {
    $deploy = Find-DeployFolder
    if (-not $deploy) { Append-Log '배포 폴더를 찾지 못했습니다.'; return }
    $script = Join-Path $deploy 'run-service.ps1'
    if (-not (Test-Path $script)) { Append-Log "run-service.ps1 이 없습니다: $script"; return }
    # 장시간 실행 프로세스: 별도 콘솔 창에서 계속 실행
    Start-Process powershell.exe -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',"`"$script`"") -WorkingDirectory $deploy
    Append-Log '서비스 실행 요청됨 — 새 콘솔 창에서 실행 중입니다. (종료하려면 해당 창을 닫으세요)'
}

function Invoke-Verify {
    Append-Log '=== 동작 검증 시작 ==='
    try {
        $status = Invoke-RestMethod 'http://127.0.0.1:9191/api/status' -TimeoutSec 5
        Append-Log ('/api/status: ' + ($status | ConvertTo-Json -Compress))
    } catch {
        Append-Log '서비스가 응답하지 않습니다 (http://127.0.0.1:9191).'
        Append-Log '서비스 실행(4번) 후 다시 시도하세요.'
        return
    }
    try {
        $ports = Invoke-RestMethod 'http://127.0.0.1:9191/api/ports' -TimeoutSec 5
        Append-Log ('/api/ports: ' + ($ports | ConvertTo-Json -Compress))
    } catch {
        Append-Log '/api/ports 조회 실패.'
    }
    # 왕복 테스트 (별도 프로세스)
    $rt = Join-Path $script:root 'tools\test-roundtrip.ps1'
    $deploy = Find-DeployFolder
    if ($deploy -and (Test-Path (Join-Path $deploy 'tools\test-roundtrip.ps1'))) {
        $rt = Join-Path $deploy 'tools\test-roundtrip.ps1'
    }
    if (Test-Path $rt) {
        Invoke-ProcessAction '왕복 테스트' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$rt`""
    } else {
        Append-Log "test-roundtrip.ps1 없음: $rt"
    }
}

# ---------------------------------------------------------------------------
# 7. 이벤트 연결
# ---------------------------------------------------------------------------
function Set-Mode([bool]$build) {
    if ($build) {
        $BuildPanel.Visibility = 'Visible'
        $InstallPanel.Visibility = 'Collapsed'
    } else {
        $BuildPanel.Visibility = 'Collapsed'
        $InstallPanel.Visibility = 'Visible'
    }
    Update-Environment
}

(Get-Ctrl 'ModeBuild').Add_Click({ Set-Mode $true })
(Get-Ctrl 'ModeInstall').Add_Click({ Set-Mode $false })
(Get-Ctrl 'RefreshBtn').Add_Click({ Update-Environment })

# 빌드 PC
(Get-Ctrl 'BuildAllBtn').Add_Click({ Invoke-FullBuild })
(Get-Ctrl 'BuildJavaBtn').Add_Click({ Invoke-ProcessAction 'Java 서비스 빌드' 'cmd.exe' "/c mvn -f `"$script:root\pom.xml`" clean package" })
(Get-Ctrl 'BuildUiBtn').Add_Click({ Invoke-ProcessAction '관리 UI 빌드' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$script:root\scripts\build-ui.ps1`"" })
(Get-Ctrl 'BuildDrvBtn').Add_Click({ Invoke-ProcessAction '드라이버 빌드' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$script:root\scripts\build-driver.ps1`" -Configuration Release" })
(Get-Ctrl 'StageBtn').Add_Click({ Invoke-ProcessAction '드라이버 스테이징+서명' 'powershell.exe' "-NoProfile -ExecutionPolicy Bypass -File `"$script:root\driver\scripts\stage-dev.ps1`" -Configuration Release" })
(Get-Ctrl 'PackageBtn').Add_Click({ Invoke-CreatePackage })

# 설치 PC
(Get-Ctrl 'InstallJdkBtn').Add_Click({ Invoke-InstallJdk })
(Get-Ctrl 'EnableTsBtn').Add_Click({ Invoke-EnableTestSigning })
(Get-Ctrl 'InstallDrvBtn').Add_Click({ Invoke-InstallDriver })
(Get-Ctrl 'RunSvcBtn').Add_Click({ Invoke-RunService })
(Get-Ctrl 'VerifyBtn').Add_Click({ Invoke-Verify })

# ---------------------------------------------------------------------------
# 8. 시작
# ---------------------------------------------------------------------------
Update-Environment
Append-Log 'OpenVSP 배포 도구 시작. 왼쪽에서 PC 환경 상태를 확인하고, 오른쪽 버튼으로 작업을 실행하세요.'

if ($SmokeTest) {
    # GUI를 띄우지 않고 초기화(환경 조사)만 검증한 뒤 종료한다.
    Append-Log '스모크 테스트: XAML 파싱 + 이벤트 연결 + 환경 조사 성공. GUI를 표시하지 않고 종료합니다.'
    exit 0
}

$window.ShowDialog() | Out-Null
