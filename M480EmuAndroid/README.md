# M480 GBA — 안드로이드용 GBA 에뮬레이터 (M480 확장 롬 매퍼 지원)

레트로아크 없이 바로 실행되는 독립 앱(APK)입니다. 코어는 libretro **gpSP**(arm64 다이나레크)이고,
M480Emu와 똑같은 **M480 확장 롬 매퍼**를 넣어 32MB를 넘는 롬(최대 512MB)을 실행합니다.

- 완성 파일: `downloads/M480EmuAndroid/M480GBA.apk` (이 브랜치의 Actions가 빌드해서 올림)
- 설치 안내: `설치안내.txt`

## 기능
- 롬은 파일 선택기(SAF)로 고름. 315MB 롬도 통째로 올리지 않고, 앞 32MB(앞 16MB + 기본 창 4개)와 게임이 고른 4MB 블록의 필요한 32KB 쪽만 읽음
- 터치 버튼: 방향키, A, B, L, R, START, SELECT, 메뉴, 빨리 감기(4배). 세로·가로 모두. 투명도 조절
- 블루투스/USB 패드: 오른쪽 버튼=A, 아래 버튼=B, L1/L2=L, R1/R2=R, START, SELECT, 오른쪽 스틱 누르기=빨리 감기, 왼쪽 스틱 누르기=메뉴. 패드를 쓰면 터치 버튼이 숨고, 화면을 누르면 다시 나옴
- SRAM 자동 저장(약 5초마다 바뀐 경우, 앱을 내릴 때). 상태 저장/불러오기 4칸(매퍼 뱅크 포함)
- 일반 GBA 롬도 그대로 실행. 파일 관리자의 "다른 앱으로 열기"로도 열림

## 매퍼 (M480Emu와 동일)
- 0x08000000–0x08FFFFFF: 파일 앞 16MB
- 0x09000000–0x09FFFFFF: 4MB 창 4개, 창 w에는 파일의 `bank[w] × 4MB` 위치가 보임 (기본 4,5,6,7)
- 롬 영역 16비트 쓰기에서 `(주소 & 0x1FFFFF8) == 0x0FFFFF0` 이면 `bank[(주소>>1)&3] = 값` (0x08FFFFF0/F2/F4/F6)
- 파일 크기를 넘는 bank 값은 무시, 32MB 이하 파일은 bank 쓰기 전체 무시. 대기 상태 미러(0x0A–0x0D)도 같은 매핑
- 상태 저장에 bank 4개 포함. 게임 세이브는 SRAM 64KB(0x0E000000)
- 코어 수정: `core/gpsp-m480.patch` (M480Emu `patches/gpsp.patch`의 매퍼 부분 + x86 다이나레크 쓰기 경로 보완)

## 구조
- `fetch_core.sh` gpSP 고정 커밋(`core/gpsp.commit`)을 받아 패치 적용 → `app/src/main/cpp/gpsp`
- `app/src/main/cpp/frontend.c` 작은 libretro 프론트엔드(영상, 소리, 입력, SAF 파일 디스크립터 VFS, 세이브)
- `app/src/main/java/com/m480/emu/` 화면(MainActivity), 터치 버튼(ControlsView), 에뮬레이션 스레드(EmuThread)
- `test/` 테스트 롬(`testrom/`, 64MB·32MB 생성), 코어 단독 시험(`harness/`), 에뮬레이터 시험 스크립트, 스크린샷
- 서명 키: `signing/m480emu.jks` (자체 키. 다음 빌드도 같은 키라서 덮어쓰기 업데이트가 됨)

## 빌드
```
./fetch_core.sh
./gradlew assembleRelease          # Android SDK + NDK 26.3 + CMake 3.22.1
test/run_core_tests.sh /tmp/core   # 매퍼 시험 (x86_64, arm64는 qemu-aarch64)
```

## 라이선스
gpSP: GPL v2 (`https://github.com/libretro/gpsp`). 이 앱도 GPL v2를 따릅니다.
