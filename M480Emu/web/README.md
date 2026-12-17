# M480 웹 GBA 에뮬레이터 (아이폰 사파리 · 안드로이드 크롬)

브라우저에서 돌아가는 GBA 에뮬레이터입니다. 앱 설치 없이 웹 페이지로 열고, 홈 화면에 추가해 앱처럼 쓸 수 있습니다.
M480Emu 와 같은 **M480 확장 롬 매퍼**(32MB 초과 롬의 4MB 창 4개 뱅크 전환)를 지원합니다.

- 코어: libretro gpSP (M480Emu 와 같은 고정 커밋 `../patches/gpsp.commit`) + M480 매퍼 패치(`../patches/gpsp.patch`)를 그대로 쓰고,
  WebAssembly 인터프리터로 빌드합니다 (웹에는 JIT 가 없음).
- 롬은 통째로 메모리에 올리지 않습니다. Web Worker 안에서 `File.slice` + `FileReaderSync` 로
  앞 16MB 와 지금 보이는 4MB 창 4개(합계 32MB 버퍼)만 읽고, 뱅크가 바뀌면 그 창의 페이지만 다시 읽습니다.
- 롬 파일은 기기 안에서만 읽고 어디에도 올리지 않습니다. 페이지 안에는 게임 데이터가 없습니다.

## 쓰는 법
1. 페이지를 열고 **롬 파일 고르기** → 아이폰은 '파일' 앱, 안드로이드는 저장소에서 `.gba` 파일을 고릅니다.
2. 화면 터치 버튼(방향키, A, B, L, R, START, SELECT)으로 합니다. 세로·가로 화면 모두 됩니다.
3. 블루투스 패드는 연결 후 아무 버튼이나 누르면 인식됩니다 (Gamepad API).
   키보드: 방향키, X=A, Z=B, A=L, S=R, Enter=START, Shift=SELECT, Esc=메뉴.
4. 소리는 화면을 한 번 누른 뒤에 나옵니다 (아이폰 규칙). 아이폰 무음 모드에서는 안 날 수 있습니다.
5. **메뉴**
   - 상태 저장 / 불러오기 1~3번 (확장 롬의 뱅크 4개도 함께 저장)
   - 게임 세이브(SRAM 64KB)는 이 브라우저(IndexedDB)에 자동 저장됩니다.
     **세이브 내보내기 / 가져오기** 로 파일로 보관하거나 다른 기기로 옮길 수 있습니다 (.sav, 64KB. 가져오기는 128KB 까지).
     Claude 게시 페이지에서 내보내면 `.sav` 가 든 zip 으로 받아집니다 (가져오기는 zip 과 .sav 모두 됨).
   - 빨리 감기(3배), 소리 켜기/끄기, 정보 표시(fps · 현재 뱅크 · 읽은 양)
6. **홈 화면에 추가**: 아이폰 사파리 공유 버튼 → "홈 화면에 추가" / 안드로이드 크롬 메뉴 → "홈 화면에 추가".

> 아이폰 사파리는 오랫동안(7일 이상) 열지 않은 사이트의 저장 공간을 지울 수 있습니다.
> 홈 화면에 추가해서 쓰고, 가끔 세이브를 내보내 두세요.

## 파일
| 경로 | 내용 |
|---|---|
| `src/frontend.c` | gpSP 를 감싸는 작은 libretro 프론트엔드 (VFS → JavaScript 파일 읽기, 화면·소리·입력, 세이브) |
| `patches/gpsp-web.patch` | 웹 전용 패치 2가지: 뱅크 전환 때 비운 캐시 자리를 먼저 쓰기(앞 16MB 를 다시 읽지 않게), 빨리 감기 때 그리기 생략 |
| `www/index.html` | 화면, 터치 버튼, 메뉴, 소리, 게임패드, IndexedDB 저장 |
| `www/worker.js` | Web Worker: 코어 실행, 롬 부분 읽기(1MB 단위, 최근 4개만 보관) |
| `www/audio.js` | AudioWorklet: 65536Hz → 기기 출력 속도, 쌓인 양에 따라 ±0.5% 속도 조절 |
| `tools/assemble.py` | 한 파일짜리 완성본(`out/index.html`)과 홈 화면용 폴더(`out/site/`) 조립 |
| `test/testrom/` | 매퍼 시험 롬 (arm-none-eabi). 48MB 확장 롬과 32MB 일반 롬을 만든다 |
| `test/run_test.js`, `test/run_save_test.js` | Playwright 자동 확인 (아이폰 크기 화면) |

## 빌드
```
sudo apt-get install emscripten gcc-arm-none-eabi    # 우분투 24.04 기준 (Emscripten 3.1.6 에서 확인)
./build.sh                       # → out/index.html, out/site/
test/testrom/build.sh            # → test/testrom/m480test.gba (48MB), normal32.gba (32MB)
node test/run_test.js out/site test/testrom/m480test.gba 결과폴더 portrait
node test/run_save_test.js out/site test/testrom/m480test.gba 결과폴더
```
완성본은 `../../downloads/M480EmuWeb/` 에도 넣어 두었습니다. 이 폴더를 그대로 아무 https 웹 호스팅
(GitHub Pages 등)에 올리면 오프라인에서도 열리는 홈 화면 앱이 됩니다.

## 시험 롬이 확인하는 것
48MB 파일의 모든 32KB 페이지 끝에 'M480', 4MB 블록 번호, 페이지 번호를 넣고, 롬 프로그램이 뱅크를
`4567 → 8,11,9,10 → 0,1,2,3(+파일 밖 번호 99 는 무시) → 11,10,9,8` 로 바꾸며 각 창의 0·1·64·127 페이지와
대기 상태 미러(0x0A, 0x0B, 0x0D)를 읽어 맞는지 화면에 OK/NG, PASS/FAIL 로 보여 줍니다.
32MB 일반 롬에서는 같은 쓰기가 모두 무시되어야 PASS 입니다. SRAM 0xFFF0(32KB 위쪽)에 부팅 횟수를 적어
64KB SRAM 과 자동 저장도 확인합니다.

## 라이선스
gpSP: GPL v2 (`../licenses/GPLv2.txt`). 이 웹 프론트엔드도 GPL v2 로 배포합니다.
