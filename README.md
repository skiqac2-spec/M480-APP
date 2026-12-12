# M480-APP

삼성 SCH-M480 (Windows Mobile 6.1)용 앱 모음.

## 휴대폰에서 받기
M480Web 브라우저의 **내 파일함**(홈 화면 또는 메뉴 ≡)에서 이 저장소의 파일을 바로 받고 설치할 수 있습니다.
목록은 `downloads/files.txt` 에 있습니다.

| 폴더 | 내용 |
|---|---|
| `M480Web/` | TLS 1.2 웹 브라우저 소스 (BearSSL 내장) |
| `AbyssLabyrinth/` | 심연의 미궁 (1인칭 던전 RPG) 소스·데이터 |
| `M480Tube/` | 유튜브 뷰어 (240p, FFmpeg h264/aac 디코딩) 소스 + 원격 연결 설정 `m480tube_config.txt` |
| `M480Player/` | 동영상 플레이어 (M480Tube 저장 영상 오프라인 재생, 폴더 탐색, 거의 모든 코덱·형식, 영상 비율·화면 방향 자동, PIP, 이어 보기, 파일 연결) |
| `M480Music/` | 안 깨지는 뮤직 플레이어 소스 (MP3/WAV, 22kHz 출력·리미터·자동 음질 하향) |
| `D2M480/` | 디아블로2 이식판 (정품 데이터 사용) — PC용 데이터 변환기 `D2M480/converter/D2M480_Converter.html`, 엔진은 다음 단계 |
| `M480Comic/` | 만화/이미지 뷰어 소스 (SD카드 만화책 ZIP·CBZ·RAR·CBR·7Z·그림 폴더, 주소 입력 → 이미지만 화면 맞춤, 인증서 오류 무시, WebP 지원, 네트워크는 M480Web 코드 공유) |
| `M480Emu/` | 게임 에뮬레이터 모음 (PS1·GBA·패미컴·슈퍼패미컴·게임보이·메가드라이브), 반투명 화면 터치 버튼 |
| `M480Call/` | 블루투스 핸즈프리 통화 앱 (폰에 연결해 M480으로 걸기·받기·끊기, 0.1 테스트판) |
| `M480Home/` | 홈 화면 런처 (큰 아이콘·시계·배터리, 전체 앱, 실행 중 앱 닫기, 오늘 화면 대신) |
| `M480Batt/` | 배터리 진단 (갑자기 꺼짐 원인 판정, 전압·전원 사건 기록, 깨어날 때 전압 하락 측정) |
| `M480Mac/` | 매킨토시 에뮬레이터 (Mini vMac 기반 Mac II, 맥 OS 7.5 컬러 256색, 화면 절반 축소, 터치 마우스·버튼, 디스크 고르기) — ROM·디스크 이미지는 직접 준비 |
| `M480Cap/` | 화면 캡처·녹화 (저장 폴더 고르기, PNG/JPG 캡처, MJPEG AVI 녹화·앱(게임) 소리·마이크 소리, 떠 있는 단추, 하드웨어 단추 지정, 갤러리·영상 재생) |
| `M480Files/` | 파일 탐색기 (아이폰 '파일' 앱 모양, 위치 고르기로 쉬운 이동·복사, ZIP·7Z·RAR(RAR5)·TAR·GZ 풀기, ZIP 만들기, 휴지통, 소프트키·스크롤 버튼) |
| `M480Share/` | PC 주고받기 (와이파이로 PC↔M480 파일 전송, M480Cap 캡처 자동 보내기) — PC 쪽 `M480Share_PC.exe` 포함 |
| `M480BTCheck/` | 블루투스 마우스·키보드 진단 (스택 종류·내장 HID 드라이버·직접 연결 시험, 마우스 시험 화면) — M480Mouse 준비용 |
| `M480Radio/` | 인터넷 라디오 (KBS·MBC·SBS·EBS·CBS·YTN·국악·tbn 실시간, HLS/AAC 직접 디코딩, 22kHz·리미터 안 깨지는 출력, 즐겨찾기, 꺼짐 예약, 채널 목록 자동 업데이트) |
| `M480Rom/` | 롬 도구 (순정 롬 백업: M480 앱이 내장 플래시를 읽어 메모리카드에 저장·와이파이로 전송, 윈도우11 PC 프로그램 `M480RomTool_PC.exe`가 받기·MD5 검사·PartNN.raw 나누기, 롬 설치 화면은 다운로드 모드 확인 전까지 잠금) |
| `M480Slim/` | 경량화 도구 (플래시 없이: 자동실행·오늘 화면 항목 끄기, 글자·파일 캐시, 애니메이션 끄기, 메모리 자동 확보, 휴대폰 전파 끄기, 임시 파일 정리, 처음 값 백업·모두 되돌리기, 2단계 롬용 보고서) |
| `M480Poker/` | 블라인드 포커 (2~4명 카드 게임, 엎은 카드 공개·교환, 22장 조커 덱·특수 족보, 줄/테이블(4방향) 화면, CPU 상대) |
| `downloads/AbyssPaladin/` | ABYSS PALADIN GBA 게임 (act1~5.gba, M480Emu로 실행) — 소스는 `skiqac2-spec/abyss-paladin-gba` 저장소 |
| `downloads/` | 휴대폰용 완성 파일 + 파일 목록(files.txt) |
| `tools/update_manifest.py` | `downloads/files.in` → `files.txt` (크기 자동 기입) |

> 저장소가 **비공개**이면 휴대폰에서 받을 때 GitHub 토큰이 필요합니다
> (M480Web > 내 파일함 > 파일함 설정, 또는 `github_token.txt`).

## 빌드
- M480Web: `cd M480Web && make ce` (cegcc `/opt/cegcc` 필요), PC 테스트판 `make win`
- AbyssLabyrinth: Actions 탭의 빌드 결과 또는 `make wm`
- M480Tube: Actions 탭의 빌드 결과, 또는 `./build_ffmpeg.sh ce && make ce` (PC 테스트판 `./build_ffmpeg.sh win && make win`)
- M480Player: `cd M480Player && ./build_ffmpeg.sh ce && make ce` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드, downloads/ 자동 반영. PC 디코딩 시험 `./build_ffmpeg.sh host && make test`
- M480Music: `cd M480Music && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480Emu: `cd M480Emu && ./build.sh && ./package.sh` (cegcc 필요, 코어 소스 자동 다운로드) — Actions 탭에서 cab·zip 자동 빌드
- M480Home: `cd M480Home && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480Batt: `cd M480Batt && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480Call: `cd M480Call && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480Mac: `cd M480Mac && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480Cap: `cd M480Cap && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드
- M480BTCheck: `cd M480BTCheck && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드, downloads/ 자동 반영
- M480Files: `cd M480Files && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드, PC 미리보기 `test/preview/build.sh`
- M480Share: `cd M480Share && make` (cegcc + mingw-w64 필요, PC 프로그램도 같이) — Actions 탭에서 exe·cab 자동 빌드, 통신 시험 `make test`
- M480Rom: `cd M480Rom && make` (cegcc + mingw-w64 x86_64 필요, PC 프로그램도 같이) — Actions 탭에서 exe·cab 자동 빌드, downloads/ 자동 반영, M480 쪽 화면 미리보기 `make preview SCR=0~2`
- M480Slim: `cd M480Slim && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드, downloads/ 자동 반영, 화면 미리보기 `make preview TAB=0~4` (mingw-w64 + wine)
- M480Poker(블라인드 포커): `cd M480Poker && make` (cegcc 필요) — Actions 탭에서 exe·cab 자동 빌드, 화면 미리보기 `make shots`
- M480Radio: `cd M480Radio && make cab` (cegcc + `../M480Tube/build_ffmpeg.sh ce` 필요) — Actions 탭에서 exe·cab 자동 빌드, 실제 방송 수신 시험 `make hosttest && ./hosttest`, 화면 미리보기 `make shots`
- M480Comic: `cd M480Comic && make ce` (cegcc 필요, `../M480Web` 소스 사용), PC 테스트판 `make win`
