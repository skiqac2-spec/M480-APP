/* KTF WIPI-C native runtime: loader, stubs, AOT Java bridge.
 * Structure layouts follow the KTF platform as documented by the WIE
 * project (MIT, github.com/dlunch/wie); code here is an independent C
 * implementation for running the binary natively. */
#include "ktf_int.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef UNDER_CE
#include <windows.h>
#else
#include <sys/mman.h>
#endif

KtfRt K;
u32 ktf_last_lr;
void (*ktf_log_hook)(const char *s);

void klog(const char *fmt, ...)
{
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (ktf_log_hook) ktf_log_hook(b); else pal_log(b);
}

/* ------------------------------------------------------------ memory */
static u8 *exec_alloc(u32 size)
{
#ifdef UNDER_CE
    return (u8 *)VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
#else
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : (u8 *)p;
#endif
}

void ktf_flush_icache(void *p, u32 n)
{
#ifdef UNDER_CE
    (void)p; (void)n;
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
#else
    __builtin___clear_cache((char *)p, (char *)p + n);
#endif
}

/* bump allocator inside the image region (classes, names, stubs) */
void *arena(u32 n)
{
    u8 *p;
    n = (n + 7) & ~7u;
    if (K.arena_used + n > K.arena_size) { klog("ktf: arena full"); return NULL; }
    p = K.arena + K.arena_used;
    K.arena_used += n;
    memset(p, 0, n);
    return p;
}

char *arena_str(const char *s)
{
    char *d = (char *)arena((u32)strlen(s) + 1);
    if (d) strcpy(d, s);
    return d;
}

/* ------------------------------------------------------------ stubs */
extern void ktf_dispatch_entry(void);

u32 ktf_stub(u32 id)
{
    u16 *t;
    u32 *s;
    /* Thumb entry (the game reaches platform code with Thumb "mov pc, rX"):
     *   bx pc ; nop           -> switch to ARM at +4
     *   ldr r12, [pc]         -> id
     *   ldr pc,  [pc]         -> ktf_dispatch_entry */
    if (K.stub_used + 20 > K.stub_size) { klog("ktf: stub area full"); return 0; }
    t = (u16 *)(K.stubs + K.stub_used);
    K.stub_used += 20;
    t[0] = 0x4778;
    t[1] = 0x46C0;
    s = (u32 *)(t + 2);
    s[0] = 0xE59FC000;
    s[1] = 0xE59FF000;
    s[2] = id;
    s[3] = (u32)(uintptr_t)ktf_dispatch_entry;
    ktf_flush_icache(t, 20);
    return (u32)(uintptr_t)t | 1;
}

/* id ranges */
#define ID_INIT   0x0100      /* init / JB interface */
#define ID_WIPIC  0x1000      /* 0x1000 + table*0x100 + index */
#define ID_JAVA   0x100000    /* + method serial*2 (+1 = native entry) */

u64 ktf_dispatch(u32 id, u32 *a)
{
    if (id >= ID_JAVA) return java_dispatch(id - ID_JAVA, a);
    if (id >= ID_WIPIC) return wipic_dispatch((id - ID_WIPIC) >> 8, (id - ID_WIPIC) & 0xff, a);
    return init_dispatch(id - ID_INIT, a);
}

u32 stub_init(int n) { return ktf_stub(ID_INIT + n); }
u32 stub_wipic(int table, int idx) { return ktf_stub(ID_WIPIC + table * 0x100 + idx); }
u32 stub_java(int serial, int native) { return ktf_stub(ID_JAVA + serial * 2 + native); }

/* ------------------------------------------------------------ guest calls */
u32 gcall(u32 fn, int n, ...)
{
    u32 a[12];
    int i;
    va_list ap;
    va_start(ap, n);
    for (i = 0; i < n && i < 12; i++) a[i] = va_arg(ap, u32);
    va_end(ap);
    return (u32)ktf_call((void *)(uintptr_t)fn, a, n);
}

u64 gcall64(u32 fn, const u32 *a, int n) { return ktf_call((void *)(uintptr_t)fn, a, n); }

/* ------------------------------------------------------------ loader */
typedef struct WipiExe { u32 exe_interface, name, unk1, unk2, fn_unk1, fn_init, unk3, unk4, fn_visit_gc_roots, unk5; } WipiExe;
typedef struct ExeInterface { u32 functions, name, unk[6]; } ExeInterface;
typedef struct ExeFns { u32 unk1, unk2, fn_init, fn_get_default_dll, fn_get_class, fn_unk2, fn_is_native_class_address; } ExeFns;

enum { I_GET_INTERFACE, I_THROW, I_THROW_INSTANCE, I_UNK2, I_IS_INSTANCE, I_NEW, I_ARRAY_NEW, I_VISIT_ROOT, I_CLASS_LOAD,
       I_UNK7, I_UNK8, I_ALLOC,
       J_JUMP1 = 32, J_JUMP2, J_JUMP3, J_GET_METHOD, J_GET_FIELD, J_SAFEPOINT, J_STACK_OVF, J_MON_ENTER, J_MON_EXIT,
       J_REGISTER_CLASS, J_REGISTER_STRING, J_CALL_NATIVE, J_UNK1 };

extern void ktf_java_jump_1(void), ktf_java_jump_2(void), ktf_java_jump_3(void);

static u32 jb_interface(void)
{
    u32 *t = (u32 *)arena(13 * 4);
    t[0] = stub_init(J_UNK1);
    t[1] = (u32)(uintptr_t)ktf_java_jump_1 | 1;     /* Thumb code */
    t[2] = (u32)(uintptr_t)ktf_java_jump_2 | 1;
    t[3] = (u32)(uintptr_t)ktf_java_jump_3 | 1;
    t[4] = stub_init(J_GET_METHOD);
    t[5] = stub_init(J_GET_FIELD);
    t[6] = stub_init(J_SAFEPOINT);
    t[7] = stub_init(J_STACK_OVF);
    t[8] = stub_init(J_MON_ENTER);
    t[9] = stub_init(J_MON_EXIT);
    t[10] = stub_init(J_REGISTER_CLASS);
    t[11] = stub_init(J_REGISTER_STRING);
    t[12] = stub_init(J_CALL_NATIVE);
    return (u32)(uintptr_t)t;
}

static u32 get_interface(const char *name)
{
    klog("ktf: get_interface(%s)", name);
    if (!strcmp(name, "WIPI_JBInterface")) return K.jb ? K.jb : (K.jb = jb_interface());
    if (!strcmp(name, "WIPIC_knlInterface")) return wipic_knl_interface();
    if (!strcmp(name, "MXUserMemInterf")) return wipic_usermem_interface();
    if (!strcmp(name, "WIPICX_incMemInterface")) { extern u32 wipic_incmem_interface(void); return wipic_incmem_interface(); }
    klog("ktf: unknown interface %s", name);
    return 0;
}

u64 init_dispatch(int n, u32 *a)
{
    switch (n) {
    case I_GET_INTERFACE: return get_interface((const char *)(uintptr_t)a[0]);
    case I_THROW: return jthrow_name((const char *)(uintptr_t)a[0]);
    case I_THROW_INSTANCE: return jthrow((JObj *)(uintptr_t)a[0]);
    case I_UNK2: klog("ktf: array alloc failed callback"); return 0;
    case I_IS_INSTANCE: return jis_instance((JObj *)(uintptr_t)a[1], (JClass *)(uintptr_t)a[0]);
    case I_NEW: return (u32)(uintptr_t)jnew((JClass *)(uintptr_t)a[0]);
    case I_ARRAY_NEW: return (u32)(uintptr_t)jnew_array((JClass *)(uintptr_t)a[0], (int)a[1]);
    case I_VISIT_ROOT: return 0;
    case I_CLASS_LOAD: {
        JClass *c = jclass_find((const char *)(uintptr_t)a[1]);
        *(u32 *)(uintptr_t)a[0] = (u32)(uintptr_t)c;
        return c ? 0 : 1;
    }
    case I_ALLOC: { void *p = calloc(1, a[0] ? a[0] : 1); return (u32)(uintptr_t)p; }
    case J_GET_METHOD: return (u32)(uintptr_t)jget_method((JClass *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1]);
    case J_GET_FIELD: return (u32)(uintptr_t)jget_field((JClass *)(uintptr_t)a[0], (const char *)(uintptr_t)a[1]);
    case J_SAFEPOINT: case J_STACK_OVF: return 0;
    case J_MON_ENTER: case J_MON_EXIT: return 0;
    case J_REGISTER_CLASS: jinit_class((JClass *)(uintptr_t)a[0]); return 0;
    case J_REGISTER_STRING: return (u32)(uintptr_t)jstring_register(a[0], a[1]);
    case J_CALL_NATIVE: {
        u32 *data = (u32 *)(uintptr_t)a[1];
        u64 r = gcall64(a[0], (u32 *)&data, 1);
        data[0] = (u32)r; data[1] = (u32)(r >> 32);
        return (u32)(uintptr_t)data;
    }
    }
    klog("ktf: unhandled init/jb function %d (%x %x %x %x)", n, a[0], a[1], a[2], a[3]);
    return 0;
}

/* ------------------------------------------------------------ start */
static const char *prim_arrays[8] = { "[Z", "[C", "[F", "[D", "[B", "[S", "[I", "[J" };

int ktf_load_binary(KtfGame *g, char *err, int errmax)
{
    u32 total = g->client_len + g->bss;
    u32 region;
    WipiExe *exe;
    ExeInterface *ei;
    u32 p0, p3[12], p4[12], r;
    int i;

    static const u8 magic[12] = { 0x04, 0xe0, 0xc0, 0x46, 0x24, 0x02, 0x04, 0x20, 0x01, 0x00, 0x02, 0x00 };
    if (g->client_len < 64 || memcmp(g->client, magic, 12)) {
        snprintf(err, errmax, "지원하지 않는 client.bin 형식");
        return 0;
    }
    K.arena_size = 6 << 20;
    K.stub_size = 256 << 10;
    region = ((total + 4095) & ~4095u) + K.arena_size + K.stub_size;
    K.image = exec_alloc(region);
    if (!K.image) { snprintf(err, errmax, "메모리 부족 (%u KB)", region >> 10); return 0; }
    memset(K.image, 0, region);
    memcpy(K.image, g->client, g->client_len);
    K.image_size = total;
    K.arena = K.image + ((total + 4095) & ~4095u);
    K.stubs = K.arena + K.arena_size;
    K.arena_used = K.stub_used = 0;
    K.class_base = (u32)(uintptr_t)K.arena;
    ktf_flush_icache(K.image, total);
    klog("ktf: image %p size %u bss %u", K.image, g->client_len, g->bss);

    /* thread context: init param1 points at a cell holding the current context */
    K.thread_ctx = (KtfThreadCtx *)arena(sizeof(KtfThreadCtx));
    K.thread_cell = (u32 *)arena(16);
    K.thread_cell[0] = (u32)(uintptr_t)K.thread_ctx;

    java_boot();

    exe = (WipiExe *)(uintptr_t)gcall((u32)(uintptr_t)K.image + 1, 1, g->bss);
    if (!exe) { snprintf(err, errmax, "client.bin 시작 실패 (bss 크기 불일치)"); return 0; }
    K.exe = exe;
    ei = (ExeInterface *)(uintptr_t)exe->exe_interface;
    K.exefns = (ExeFns *)(uintptr_t)ei->functions;
    klog("ktf: exe %p name %s init %x", exe, exe->name ? (char *)(uintptr_t)exe->name : "?", K.exefns->fn_init);

    p0 = (u32)(uintptr_t)arena(16);   /* safepoint flag = 0 */
    memset(p3, 0, sizeof p3);
    for (i = 0; i < 8; i++) p3[4 + i] = (u32)(uintptr_t)jclass_find(prim_arrays[i]);
    memset(p4, 0, sizeof p4);
    p4[0] = stub_init(I_GET_INTERFACE);
    p4[1] = stub_init(I_THROW);
    p4[2] = stub_init(I_THROW_INSTANCE);
    p4[3] = stub_init(I_UNK2);
    p4[4] = stub_init(I_IS_INSTANCE);
    p4[5] = stub_init(I_NEW);
    p4[6] = stub_init(I_ARRAY_NEW);
    p4[7] = stub_init(I_VISIT_ROOT);
    p4[8] = stub_init(I_CLASS_LOAD);
    p4[9] = stub_init(I_UNK7);
    p4[10] = stub_init(I_UNK8);
    p4[11] = stub_init(I_ALLOC);
    {
        u32 *pp3 = (u32 *)arena(sizeof p3), *pp4 = (u32 *)arena(sizeof p4);
        memcpy(pp3, p3, sizeof p3);
        memcpy(pp4, p4, sizeof p4);
        r = gcall(K.exefns->fn_init, 5, p0, (u32)(uintptr_t)K.thread_cell, K.class_base, (u32)(uintptr_t)pp3, (u32)(uintptr_t)pp4);
    }
    if (r) { snprintf(err, errmax, "client.bin 초기화 실패 (%x)", r); return 0; }
    r = gcall(exe->fn_init, 0);
    if (r) { snprintf(err, errmax, "게임 초기화 실패 (%x)", r); return 0; }
    K.loaded = 1;
    klog("ktf: binary initialised");
    return 1;
}

JClass *ktf_binary_class(const char *name)
{
    char *n;
    u32 r;
    if (!K.exefns || !K.exefns->fn_get_class) return NULL;
    n = arena_str(name);
    r = gcall(K.exefns->fn_get_class, 1, (u32)(uintptr_t)n);
    return (JClass *)(uintptr_t)r;
}

void ktf_debug_find(u32 off)
{
    u32 v = P2U(K.image) + off, i;
    for (i = 0; i + 4 <= K.image_size; i += 4) {
        u32 w = *(u32 *)(K.image + i);
        if (w >= v - 16 && w <= v + 4) klog("ktf: find %x: %x at image+%x", off, w - P2U(K.image), i);
        if (w == off) klog("ktf: find raw %x at image+%x", off, i);
    }
}
