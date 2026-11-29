/* M480Cap ↔ M480CapHook.dll 공유 메모리 */
#ifndef M480CAP_HOOKSHM_H
#define M480CAP_HOOKSHM_H
#define CAP_SHM_NAME L"M480CapAudio"
#define CAP_RING     (1024 * 1024)   /* 약 6초 (44.1kHz 스테레오) */
typedef struct {
    volatile DWORD wpos;          /* 지금까지 쓴 총 바이트 (링 위치 = wpos % CAP_RING) */
    volatile DWORD rate, ch, bits;
    volatile DWORD fmt_state;     /* 0 모름, 1 재서 알아냄, 2 정확 (waveOutOpen) */
    volatile DWORD fmt_pid;
    volatile DWORD target_pid;    /* 녹화 중인 앱 (M480Cap 이 정함) */
    volatile DWORD active;        /* 1 = 녹화 중, 복사함 */
    volatile DWORD queued;        /* 앱이 미리 쌓아 둔 바이트 (지연) */
    volatile DWORD writes;        /* 복사한 횟수 (확인용) */
    volatile DWORD hooked;        /* 연결된 앱 수 (확인용) */
    volatile DWORD d_mods;        /* 확인용: 살펴본 모듈 수 */
    volatile DWORD d_flags;       /* 1 dsound, 2 SDL, 4 gx(GAPI) 이 불려 있음 */
    volatile DWORD d_exe;         /* exe 에서 바꾼 함수 수 */
    volatile DWORD d_dll;         /* DLL 에서 바꾼 함수 수 */
    volatile DWORD d_calls;       /* 바꾼 waveOutWrite 가 불린 횟수 (녹화 아닐 때도) */
    char data[CAP_RING];
} CapShm;
#endif
