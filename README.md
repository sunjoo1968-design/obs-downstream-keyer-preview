## SJ-DSK v1.0.9 · SunjooAn

- OBS가 같은 ID의 독 등록을 거부하면 새로 만든 DSK를 즉시 정리합니다. 메인 창 왼쪽 위에 등록되지 않은 조작부가 남아 파일 메뉴를 가리는 문제를 방지합니다.
- 하단 버전 줄을 제거했습니다. 버전은 SJ-Manager에서 확인하세요. 기존 독 ID와 설정 저장 형식은 유지됩니다.
- OBS 33 Windows x64용입니다. 방송 종료 후 OBS를 닫고 SJ-Manager에서 버전 확인 → SJ-DSK 업데이트를 진행하세요. 중복 플러그인이 설치돼 있으면 기존 독이 우선합니다. OBS 로그에서 Duplicate library 경고를 확인하세요.

> SJ-DSK 1.0.8 · SunjooAn · OBS 33 Windows x64
>
> 방송과 녹화를 마치고 OBS를 종료한 뒤 기존 sj-downstream-keyer 폴더를 플러그인 경로 밖에 백업하세요. 압축을 풀고 obs-studio/plugins/sj-downstream-keyer 폴더를 C:\ProgramData\obs-studio\plugins 아래 기존 폴더 위치에 복사합니다. OBS 재시작 후 DSK 표시와 숨김에 서서히 사라지기 및 시간을 확인하세요. 아래의 과거 버전 기록은 이번 설치에 적용하지 않습니다.
>
> 비동기 이미지가 OFF 시 즉시 사라지던 문제를 수정했습니다. 페이드 종료 시점까지 같은 전환 소스로 렌더링합니다. Stream Deck 사용 시 SJ-Controller Pro v2.1.4를 함께 설치하세요.

# SJ-DSK

SunjooAn · v1.0.8 · OBS 33 전용 · Windows x64

전환 도중 Off를 눌렀을 때 이전 전환이 남지 않도록 처리했습니다. 좁은 독에서 버튼의 좌우 여백을 줄였습니다.

Preview와 Take·Off를 두 줄로 배치했습니다. 송출 중인 키는 독에서 Off 후 삭제할 수 있습니다. ALL OFF는 현재 독의 모든 키를 내립니다. PGM 옆에 자동 해제까지 남은 초가 표시됩니다. 이전 버전의 설치 및 배포 기록은 아래에 보존합니다. 이번 버전은 ZIP 내 설치 안내를 따르세요.

---

# OBS 다운스트림키 프리뷰

제작자 SunjooAn · 버전 1.0.5 · Windows x64 · OBS 32.2.2 및 33.0.3

기존 Downstream Keyer의 제작자는 Exeldro입니다. 이 버전은 `camlovelgh` 포크의 `ea553ff`를 바탕으로 했습니다. 배포 파일에 OBS와 Downstream Keyer의 원본 라이선스를 포함했습니다.

## 설치와 사용

1. 방송과 녹화를 마치고 OBS를 닫습니다. 이전 `OBS Studio DSK` 실행 항목을 설치했다면 Windows의 **설치된 앱**에서 그 항목을 제거할 수 있습니다.
2. OBS 32.2.2에는 `OBS32-DSK-1.0.5-Windows-x64.zip`을, OBS 33.0.3에는 `OBS33-DSK-1.0.5-Windows-x64.zip`을 사용합니다. ZIP을 풀고 `obs-studio` 폴더를 `C:\ProgramData`에 복사합니다. 폴더를 합치고 기존 다운스트림키 파일을 교체합니다. 기존 DLL과 로캘로 되돌려야 한다면 교체 전에 `C:\ProgramData\obs-studio\plugins\downstream-keyer`를 백업합니다.
3. 평소 쓰던 **OBS Studio**를 엽니다. **독 → 다운스트림키**를 열고, **스튜디오 모드**에서 Tie를 끈 상태로 **Preview**를 켭니다.
4. 키를 고르면 기본 프리뷰의 배경 장면 위에 표시됩니다. **Take**로 프로그램에 올리고 **Off**로 뺍니다. 프리뷰 선택은 유지되어 같은 키를 다시 올릴 수 있습니다. 대기 중인 선택을 취소하려면 **Preview**를 끕니다.

OBS 32.2.2는 `downstream-keyer\bin\64bit`의 DLL을, OBS 33.0.3은 `downstream-keyer` 바로 아래의 DLL을 로드합니다. 공용 로캘은 `downstream-keyer\data`에 있습니다. OBS 32에서 OBS 설치 폴더의 `obs-plugins\64bit\downstream-keyer.dll`을 쓰던 환경이라면, 그 이전 플러그인을 백업한 뒤 해당 폴더 밖으로 옮겨 OBS가 새 플러그인을 로드하도록 합니다.

제거하려면 OBS를 닫고 `C:\ProgramData\obs-studio\plugins\downstream-keyer`에 설치한 파일을 지웁니다. 이전 플러그인을 백업했다면 해당 폴더를 복원할 수 있습니다.

기본 프리뷰 연결은 검증한 공식 Windows x64 OBS 실행 파일에서 활성화됩니다. OBS 버전이 바뀌면 해당 실행 파일에 맞춰 검증한 플러그인이 필요합니다. 키가 겹치는 영역에서는 프리뷰의 편집 가이드가 일부 가려질 수 있습니다.

## 빌드와 검증

- 빌드할 때마다 [OBS 공식 릴리스](https://github.com/obsproject/obs-studio/releases)에서 32·33 계열의 최신 정식판을 확인합니다.
- CMake에 대상별 `OBS_SOURCE_DIR`, `OBS_IMPORT_DIR`, `CMAKE_PREFIX_PATH` 및 검증에 쓸 공식 `obs64.exe`를 `OBS_STOCK_EXECUTABLE`로 지정합니다. 플러그인이 실행 파일과 Qt 버전을 확인한 뒤 해당 OBS의 기본 프리뷰에 그리기 콜백을 붙입니다.
- 두 버전의 `downstream-keyer.dll`을 `Build-PluginZip.ps1`에 전달합니다. OBS 32.2.2용과 33.0.3용 설치 ZIP이 각각 생성됩니다.
- `tests/Run-IsolatedTest.ps1`의 `-PreinstalledPlugin` 옵션은 별도 OBS 복사본에서 패키지의 플러그인을 검증합니다. `DSK_BUILD_TEST_PROBE=ON`으로 빌드한 테스트 모듈을 함께 사용합니다.

소스 기준은 [OBS 32.2.2](https://github.com/obsproject/obs-studio/tree/32.2.2), [OBS 33.0.3](https://github.com/obsproject/obs-studio/tree/33.0.3), [DSK 포크 ea553ff](https://github.com/camlovelgh/obs-downstream-keyer/tree/ea553ff6b99340ea9f1da256ece1fc9f805a70a1)입니다.
