/* KTF runtime internals */
#ifndef KTF_INT_H
#define KTF_INT_H
#include "ktf.h"
#include "pal.h"

/* --- KTF in-memory Java structures (32-bit) --- */
typedef struct JMethod JMethod;
typedef struct JClass JClass;

typedef struct JDesc {
    const char *name;
    u32 unk1;
    JClass *parent;
    JMethod **methods;           /* NULL terminated */
    JClass **ifaces;
    void *fields;                /* JField** (NULL terminated) or element class for arrays */
    u16 method_count, fields_size, access, iface_count, unk7, unk8;
} JDesc;

struct JClass {
    u32 next;
    u32 unk1;
    JDesc *desc;
    JMethod **vtable;            /* NULL terminated */
    u16 vtable_count;
    u16 flag;                    /* 8 = initialised */
};

struct JMethod {
    u32 body;                    /* fn(0, this, args...) */
    JClass *cls;
    u32 native_or_exc;           /* native fn(args*) or exception table */
    const char *name;            /* tag byte + "descriptor+name" */
    u16 exc_count, frame_size, vtidx, access;
    u32 unk6;
};

typedef struct JField {
    u32 access;
    JClass *cls;
    const char *name;            /* tag byte + "descriptor+name" */
    u32 off_or_val;
} JField;

typedef struct JObj {
    u32 *fields;                 /* [class offset << 5][fields...] */
    JClass *cls;
} JObj;

typedef struct KtfThreadCtx {
    u32 unk[7];
    u32 stack_limit;
    u32 cur_handler;
    u32 pad[7];
} KtfThreadCtx;

enum { ACC_PUBLIC = 1, ACC_PRIVATE = 2, ACC_PROTECTED = 4, ACC_STATIC = 8, ACC_FINAL = 0x10, ACC_NATIVE = 0x100,
       ACC_INTERFACE = 0x200, ACC_ABSTRACT = 0x400 };

/* native (C-implemented) Java method: args[0] = this (if not static) */
typedef u64 (*JNat)(u32 *args);

typedef struct KtfRt {
    u8 *image; u32 image_size;
    u8 *arena; u32 arena_size, arena_used;
    u8 *stubs; u32 stub_size, stub_used;
    u32 class_base;
    KtfThreadCtx *thread_ctx;
    u32 *thread_cell;
    void *exe;
    struct ExeFns *exefns;
    u32 jb;
    int loaded;
    KtfGame *game;
} KtfRt;
extern KtfRt K;

void klog(const char *fmt, ...);
void *arena(u32 n);
char *arena_str(const char *s);
void ktf_flush_icache(void *p, u32 n);
u32 ktf_stub(u32 id);
u32 stub_init(int n);
u32 stub_wipic(int table, int idx);
u32 stub_java(int serial, int native);
u32 gcall(u32 fn, int n, ...);
u64 gcall64(u32 fn, const u32 *a, int n);
u64 ktf_call(void *fn, const u32 *args, int n);
void ktf_unwind(u32 ctx, u32 target, u32 restore_fn);
u64 init_dispatch(int n, u32 *a);
u64 java_dispatch(u32 n, u32 *a);
u64 wipic_dispatch(int table, int idx, u32 *a);
u32 wipic_knl_interface(void);
u32 wipic_usermem_interface(void);
int ktf_load_binary(KtfGame *g, char *err, int errmax);
JClass *ktf_binary_class(const char *name);

/* java layer */
void java_boot(void);
JClass *jclass_find(const char *name);
JMethod *jget_method(JClass *c, const char *fullname);
JMethod *jfind_method(JClass *c, const char *name, const char *desc);
JField *jget_field(JClass *c, const char *fullname);
void jinit_class(JClass *c);
JObj *jnew(JClass *c);
JObj *jnew_array(JClass *ac, int n);
JObj *jnew_array_of(const char *name, int n);
u32 jis_instance(JObj *o, JClass *c);
u32 jthrow_name(const char *cls);
u32 jthrow(JObj *e);
JObj *jstring_register(u32 ptr, u32 len);
JObj *jstring_utf8(const char *s);
JObj *jstring_u16(const u16 *s, int n);
int jstring_get(JObj *s, char *out, int max);      /* UTF-8 */
const char *jclass_name(JClass *c);
u64 jcall_virtual(JObj *o, const char *name, const char *desc, int n, ...);
u64 jcall_method(JMethod *m, JObj *self, int n, const u32 *args);
static inline u32 *jfields(JObj *o) { return o->fields + 1; }
static inline int jarray_len(JObj *a) { return (int)a->fields[1]; }
static inline void *jarray_data(JObj *a) { return a->fields + 2; }
#define P2U(p) ((u32)(uintptr_t)(p))
#define U2P(t, u) ((t)(uintptr_t)(u))
#endif
