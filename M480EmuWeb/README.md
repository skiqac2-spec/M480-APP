# M480Emu Web (GBA 웹 에뮬레이터)

아이폰 사파리·안드로이드 크롬에서 돌아가는 GBA 에뮬레이터입니다. libretro **gpSP**(인터프리터)를 WebAssembly로 빌드했고,
**M480 확장 롬 매퍼**(32MB 초과 롬, M480Emu와 같은 동작)를 넣었습니다. 게임 데이터는 들어 있지 않습니다.

## 쓰는 법
- `롬 열기`로 .gba 파일을 고릅니다(아이폰 '파일' 앱, 안드로이드 저장소). 롬은 업로드하지 않습니다.
- 화면 버튼: 방향키·A·B·L·R·START·SELECT, 세로·가로 화면 모두(가로에서는 버튼이 게임 화면 양옆 여백에 놓여 화면을 가리지 않음). 블루투스 패드(Gamepad API)·키보드도 됩니다.
- 소리는 첫 터치 후에 켜집니다(아이폰 규칙).
- 게임 세이브(SRAM 64KB 등)는 브라우저 IndexedDB에 자동 저장, 메뉴에서 내보내기·가져오기. 상태 저장 3칸(뱅크 번호 포함).
- 홈 화면에 추가(PWA): manifest·아이콘·오프라인 캐시(sw.js, 직접 호스팅할 때).

## M480 확장 롬 매퍼
- 0x08000000–0x08FFFFFF: 파일 앞 16MB 그대로
- 0x09000000–0x09FFFFFF: 4MB 창 4개, 창 w는 파일의 `bank[w] × 4MB`를 보여 줌, 기본값 {4,5,6,7}
- 0x08FFFFF0/F2/F4/F6 에 16비트 쓰기 → bank[0..3] 변경 (`(주소 & 0x1FFFFF8) == 0x0FFFFF0`), 그 밖의 롬 쓰기는 원래 처리(GPIO)
- 파일 크기를 넘는 bank 무시, 32MB 이하 파일은 bank 쓰기 전체 무시, 대기 상태 미러(0x0A–0x0D)도 같은 매핑
- 상태 저장에 `xrom-banks` 기록 (M480Emu `patches/gpsp.patch`와 같은 키)
- 웹판 메모리 절약(`M480_XROM_RESIDENT`): 앞 16MB는 늘 올려 두고, 창마다 4MB 조각 슬롯을 가리킴(창 4 + 예비 4 = 최대 8조각).
  롬 파일은 Web Worker 안에서 WORKERFS(File.slice + FileReaderSync)로 필요한 부분만 읽음 → 315MB 롬도 메모리는 약 50MB.

## 파일
- `patches/gpsp-web.patch` (+ `gpsp.commit`) gpSP 수정, `src/web_main.c` 웹용 libretro 프론트엔드
- `web/` 결과물: `app.html`(본문) → `index.html`, `core-worker.js`, `gpsp-core.js`(wasm 내장), `gpsp-core-asmjs.js`(wasm 막힌 환경용), `audio-worklet.js`
- `test/rom/` 48MB 매퍼 시험 롬 소스(arm-none-eabi), `test/browser_test*.js` 아이폰 크기 브라우저 시험
- `test/rom/stress.c` + `make_rom315.py`: 실제 게임과 같은 315MB 시험 롬. 창 4개를 bank 4~78로 무작위 전환(두 창이 같은 bank, 3MB짜리 마지막 블록, 대기 상태 미러 포함), 범위 밖 bank(79, 200, 0x1234) 무시, 캐시 적중 구간까지 320회 확인 → `test/stress_test.js`. 결과: 오류 0, 4MB 조각 읽기 353회, wasm 메모리 96MB에서 늘지 않음 (`test/shots/stress315_*.png`)

## 빌드
```
./build.sh          # emscripten(emcc) 필요, gpSP 자동 다운로드
python3 make_index.py
```
시험 롬: `cd test/rom && arm-none-eabi-gcc -mcpu=arm7tdmi -marm -O2 -nostdlib -ffreestanding -T link.ld crt0.s main.c -o test.elf -lgcc && arm-none-eabi-objcopy -O binary test.elf test.bin && python3 make_rom.py test.bin xromtest48.gba 48`

315MB 시험 롬: `stress.c`를 같은 방법으로 빌드하되 `arm-none-eabi-objcopy -O binary -j .text`, 그다음 `python3 make_rom315.py stress.bin xromtest315.gba`
