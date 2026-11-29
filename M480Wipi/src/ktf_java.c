/* KTF AOT Java bridge: class registry, objects, strings, exceptions,
 * and the C implementations of the platform classes a Clet needs. */
#include "ktf_int.h"
#include "ktf_wipic.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ registry */
#define MAX_CLASSES 512
static struct { const char *name; JClass *c; } reg[MAX_CLASSES];
static int nreg;

typedef struct MRec { JMethod *m; JNat fn; const char *cname; int is_static; } MRec;
#define MAX_METHODS 2048
static MRec mrec[MAX_METHODS];
static int nmrec;

const char *jclass_name(JClass *c) { return c && c->desc && c->desc->name ? c->desc->name : "?"; }

static void reg_add(const char *name, JClass *c)
{
    if (nreg < MAX_CLASSES) { reg[nreg].name = arena_str(name); reg[nreg].c = c; nreg++; }
}

static JClass *reg_get(const char *name)
{
    int i;
    for (i = 0; i < nreg; i++) if (!strcmp(reg[i].name, name)) return reg[i].c;
    return NULL;
}

/* "tag" + "desc+name" comparisons */
static int name_eq(const char *full, const char *name, const char *desc)
{
    const char *p = full + 1;
    size_t dl = strlen(desc);
    if (strncmp(p, desc, dl) || p[dl] != '+') return 0;
    return !strcmp(p + dl + 1, name);
}

static void split_full(const char *full, char *name, char *desc, int max)
{
    const char *p = full + 1, *plus = strchr(p, '+');
    int dl = plus ? (int)(plus - p) : 0;
    if (dl >= max) dl = max - 1;
    memcpy(desc, p, dl); desc[dl] = 0;
    snprintf(name, max, "%s", plus ? plus + 1 : p);
}

static char *make_full(const char *name, const char *desc)
{
    size_t n = strlen(name) + strlen(desc) + 3;
    char *s = (char *)arena((u32)n);
    s[0] = 0;
    sprintf(s + 1, "%s+%s", desc, name);
    return s;
}

/* ------------------------------------------------------------ native class specs */
typedef struct NMeth { const char *name, *desc; u16 acc; JNat fn; } NMeth;
typedef struct NField { const char *name, *desc; u16 acc; } NField;
typedef struct NClass { const char *name, *parent; u16 acc; const NMeth *m; const NField *f; const char *ifaces[4]; } NClass;

static const NClass *spec_find(const char *name);

static void vt_build(JClass *c)
{
    JClass *chain[32];
    JMethod *vt[512];
    int nchain = 0, nvt = 0, i, k;
    JClass *x;
    for (x = c; x && nchain < 32; x = x->desc->parent) chain[nchain++] = x;
    for (i = nchain - 1; i >= 0; i--) {
        JMethod **m = chain[i]->desc->methods;
        for (; m && *m; m++) {
            JMethod *mm = *m;
            char n1[128], d1[256];
            if (mm->access & ACC_STATIC) continue;
            split_full(mm->name, n1, d1, sizeof n1);
            if (n1[0] == '<') continue;
            for (k = 0; k < nvt; k++) if (!strcmp(vt[k]->name + 1, mm->name + 1)) break;
            if (k < nvt) vt[k] = mm;
            else if (nvt < 511) vt[nvt++] = mm;
            if (chain[i] == c) mm->vtidx = (u16)k;
        }
    }
    c->vtable = (JMethod **)arena((nvt + 1) * 4);
    memcpy(c->vtable, vt, nvt * 4);
    c->vtable_count = (u16)nvt;
}

static JMethod *new_method(JClass *c, const char *name, const char *desc, u16 acc, JNat fn)
{
    JMethod *m = (JMethod *)arena(sizeof(JMethod));
    int serial = nmrec;
    m->cls = c;
    m->name = make_full(name, desc);
    m->access = acc;
    if (serial < MAX_METHODS) {
        mrec[serial].m = m; mrec[serial].fn = fn; mrec[serial].cname = jclass_name(c);
        mrec[serial].is_static = (acc & ACC_STATIC) != 0;
        nmrec++;
    }
    m->body = stub_java(serial, 0);
    m->native_or_exc = stub_java(serial, 1);
    return m;
}

static JClass *build_native(const NClass *s)
{
    JClass *c = (JClass *)arena(sizeof(JClass));
    JDesc *d = (JDesc *)arena(sizeof(JDesc));
    JClass *parent = s->parent ? jclass_find(s->parent) : NULL;
    int nm = 0, nf = 0, i, off;
    c->next = P2U(c) + 4;
    c->unk1 = 0x4B544631;      /* marks our platform classes */
    c->desc = d;
    d->name = arena_str(s->name);
    d->parent = parent;
    d->access = s->acc ? s->acc : ACC_PUBLIC;
    reg_add(s->name, c);          /* before methods so self references resolve */
    if (s->m) while (s->m[nm].name) nm++;
    d->methods = (JMethod **)arena((nm + 1) * 4);
    for (i = 0; i < nm; i++) d->methods[i] = new_method(c, s->m[i].name, s->m[i].desc, s->m[i].acc ? s->m[i].acc : ACC_PUBLIC, s->m[i].fn);
    d->method_count = (u16)nm;
    if (s->f) while (s->f[nf].name) nf++;
    off = parent ? parent->desc->fields_size : 0;
    {
        JField **fl = (JField **)arena((nf + 1) * 4);
        for (i = 0; i < nf; i++) {
            JField *f = (JField *)arena(sizeof(JField));
            f->access = s->f[i].acc ? s->f[i].acc : ACC_PUBLIC;
            f->cls = c;
            f->name = make_full(s->f[i].name, s->f[i].desc);
            if (f->access & ACC_STATIC) f->off_or_val = P2U(arena(8));
            else { f->off_or_val = off; off += (s->f[i].desc[0] == 'J' || s->f[i].desc[0] == 'D') ? 8 : 4; }
            fl[i] = f;
        }
        d->fields = fl;
    }
    d->fields_size = (u16)off;
    for (i = 0; i < 4 && s->ifaces[i]; i++) ;
    if (i) {
        int k;
        d->ifaces = (JClass **)arena((i + 1) * 4);
        for (k = 0; k < i; k++) d->ifaces[k] = jclass_find(s->ifaces[k]);
        d->iface_count = (u16)i;
    }
    vt_build(c);
    c->flag = 8;
    return c;
}

static JClass *build_array(const char *name)
{
    JClass *obj = jclass_find("java/lang/Object");
    JClass *c = (JClass *)arena(sizeof(JClass));
    JDesc *d = (JDesc *)arena(sizeof(JDesc));
    c->next = P2U(c) + 4;
    c->desc = d;
    d->name = arena_str(name);
    d->parent = obj;
    d->access = 0x21;
    reg_add(name, c);
    if (name[1] == 'L') {
        char en[200];
        snprintf(en, sizeof en, "%.*s", (int)strlen(name) - 3, name + 2);
        d->fields = jclass_find(en);
    } else if (name[1] == '[') d->fields = jclass_find(name + 1);
    c->vtable = obj ? obj->vtable : NULL;
    c->vtable_count = obj ? obj->vtable_count : 0;
    c->flag = 8;
    return c;
}

JClass *jclass_find(const char *name)
{
    JClass *c = reg_get(name);
    const NClass *s;
    if (c) return c;
    if (name[0] == '[') return build_array(name);
    s = spec_find(name);
    if (s) return build_native(s);
    c = ktf_binary_class(name);
    if (c) {
        klog("ktf: class %s from client.bin (%p, parent %s, %d methods)", name, c,
             c->desc && c->desc->parent ? jclass_name(c->desc->parent) : "-", c->desc ? c->desc->method_count : 0);
        reg_add(name, c);
        return c;
    }
    klog("ktf: class %s NOT FOUND", name);
    return NULL;
}

JMethod *jfind_method(JClass *c, const char *name, const char *desc)
{
    for (; c; c = c->desc->parent) {
        JMethod **m = c->desc->methods;
        for (; m && *m; m++) if ((*m)->cls == c && name_eq((*m)->name, name, desc)) return *m;
    }
    return NULL;
}

JMethod *jget_method(JClass *c, const char *full)
{
    char n[128], d[256];
    JMethod *m;
    split_full(full, n, d, sizeof n);
    m = jfind_method(c, n, d);
    if (!m && c && c->unk1 == 0x4B544631) {
        /* platform class without this method: add a logging stub */
        JMethod **old = c->desc->methods;
        int k = 0;
        while (old && old[k]) k++;
        c->desc->methods = (JMethod **)arena((k + 2) * 4);
        if (k) memcpy(c->desc->methods, old, k * 4);
        m = new_method(c, n, d, (u16)(n[0] == '<' ? ACC_PUBLIC : ACC_PUBLIC), NULL);
        m->vtidx = 0xFFFF;
        c->desc->methods[k] = m;
        c->desc->method_count = (u16)(k + 1);
        klog("ktf: method %s.%s%s missing -> stub", jclass_name(c), n, d);
    } else if (!m) klog("ktf: method %s.%s%s NOT FOUND", jclass_name(c), n, d);
    return m;
}

JField *jget_field(JClass *c, const char *full)
{
    char n[128], d[256];
    JClass *x;
    split_full(full, n, d, sizeof n);
    for (x = c; x; x = x->desc->parent) {
        JField **f = (JField **)x->desc->fields;
        if (!f || x->desc->name[0] == '[') continue;
        for (; *f; f++) if (name_eq((*f)->name, n, d)) return *f;
    }
    klog("ktf: field %s.%s %s NOT FOUND", jclass_name(c), n, d);
    return NULL;
}

void jinit_class(JClass *c)
{
    JMethod *m;
    if (!c || (c->flag & 8)) return;
    c->flag |= 8;
    if (c->desc->parent) jinit_class(c->desc->parent);
    for (m = NULL; !m; ) {
        JMethod **mm = c->desc->methods;
        for (; mm && *mm; mm++) if (name_eq((*mm)->name, "<clinit>", "()V")) { m = *mm; break; }
        break;
    }
    if (m) {
        klog("ktf: <clinit> %s", jclass_name(c));
        jcall_method(m, NULL, 0, NULL);
    }
}

/* ------------------------------------------------------------ objects */
JObj *jalloc(JClass *c, u32 fsize)
{
    JObj *o = (JObj *)calloc(1, sizeof(JObj));
    o->fields = (u32 *)calloc(1, fsize + 8);
    o->cls = c;
    o->fields[0] = (P2U(c) - K.class_base) << 5;
    return o;
}

JObj *jnew(JClass *c)
{
    if (!c) return NULL;
    jinit_class(c);
    return jalloc(c, c->desc->fields_size);
}

static int elem_size(const char *n)
{
    switch (n[1]) {
    case 'Z': case 'B': return 1;
    case 'C': case 'S': return 2;
    case 'J': case 'D': return 8;
    default: return 4;
    }
}

JObj *jnew_array(JClass *ac, int n)
{
    JObj *o;
    if (!ac || n < 0) return NULL;
    o = jalloc(ac, 4 + (u32)n * elem_size(ac->desc->name));
    o->fields[1] = (u32)n;
    return o;
}

JObj *jnew_array_of(const char *name, int n) { return jnew_array(jclass_find(name), n); }

static int is_sub(JClass *c, JClass *t)
{
    int i;
    for (; c; c = c->desc->parent) {
        if (c == t) return 1;
        for (i = 0; i < c->desc->iface_count; i++) if (is_sub(c->desc->ifaces[i], t)) return 1;
    }
    return 0;
}

u32 jis_instance(JObj *o, JClass *c)
{
    if (!o || !c) return 0;
    if (c->desc->name[0] == '[' || o->cls->desc->name[0] == '[') return o->cls == c || !strcmp(jclass_name(c), "java/lang/Object");
    return (u32)is_sub(o->cls, c);
}

/* ------------------------------------------------------------ calls */
u64 jcall_method(JMethod *m, JObj *self, int n, const u32 *args)
{
    u32 a[16];
    int i, k = 0;
    if (!m) return 0;
    if (m->access & ACC_NATIVE) {
        if (!(m->access & ACC_STATIC)) a[k++] = P2U(self);
        for (i = 0; i < n && k < 15; i++) a[k++] = args[i];
        {
            u32 pa = P2U(a);
            return gcall64(m->native_or_exc, &pa, 1);
        }
    }
    a[k++] = 0;
    if (!(m->access & ACC_STATIC)) a[k++] = P2U(self);
    for (i = 0; i < n && k < 15; i++) a[k++] = args[i];
    return gcall64(m->body, a, k);
}

u64 jcall_virtual(JObj *o, const char *name, const char *desc, int n, ...)
{
    u32 a[12];
    int i;
    JMethod *m;
    va_list ap;
    if (!o) return 0;
    m = jfind_method(o->cls, name, desc);
    if (!m) { klog("ktf: call %s.%s%s: no method", jclass_name(o->cls), name, desc); return 0; }
    va_start(ap, n);
    for (i = 0; i < n && i < 12; i++) a[i] = va_arg(ap, u32);
    va_end(ap);
    return jcall_method(m, o, n, a);
}

u64 java_dispatch(u32 n, u32 *a)
{
    u32 serial = n >> 1, native = n & 1;
    u32 *args = native ? U2P(u32 *, a[0]) : a + 1;
    MRec *r;
    if (serial >= (u32)nmrec) { klog("ktf: bad java stub %u", serial); return 0; }
    r = &mrec[serial];
    { extern int ktf_trace; if (ktf_trace) klog("> java %s.%s(%x, %x, %x)", r->cname, r->m->name + 1, args[0], args[1], args[2]); }
    if (!r->fn) {
        char nm[128], d[256];
        split_full(r->m->name, nm, d, sizeof nm);
        klog("ktf: TODO %s.%s%s", r->cname, nm, d);
        return 0;
    }
    return r->fn(args);
}

/* ------------------------------------------------------------ exceptions */
typedef struct ExcHandler { u32 method, self, old, cur_pc, exc, functions, ctx[11]; } ExcHandler;
typedef struct ExcEntry { u32 from_pc, to_pc, target, cls; } ExcEntry;

void ktf_fatal(const char *msg);

u32 jthrow(JObj *e)
{
    ExcHandler *h = U2P(ExcHandler *, K.thread_ctx->cur_handler);
    klog("ktf: throw %s", e ? jclass_name(e->cls) : "null");
    if (e && !strcmp(jclass_name(e->cls), "org/kwis/msf/core/ProgramExitException")) { ktf_fatal(NULL); return 0; }
    for (; h; h = U2P(ExcHandler *, h->old)) {
        JMethod *m = U2P(JMethod *, h->method);
        int i;
        if (!m || !m->exc_count) continue;
        for (i = 0; i < m->exc_count; i++) {
            ExcEntry *en = U2P(ExcEntry *, U2P(u32 *, m->native_or_exc)[i]);
            if (en->from_pc <= h->cur_pc && h->cur_pc < en->to_pc &&
                (!en->cls || (e && is_sub(e->cls, U2P(JClass *, en->cls))))) {
                u32 restore = U2P(u32 *, h->functions)[1];
                h->exc = P2U(e);
                K.thread_ctx->cur_handler = P2U(h);
                ktf_unwind(P2U(h) + 24, en->target, restore);
                return 0;
            }
        }
    }
    {
        char b[200];
        snprintf(b, sizeof b, "처리되지 않은 예외: %s", e ? jclass_name(e->cls) : "null");
        ktf_fatal(b);
    }
    return 0;
}

u32 jthrow_name(const char *cls)
{
    JClass *c = jclass_find(cls);
    JObj *e = c ? jnew(c) : NULL;
    return jthrow(e);
}

/* ------------------------------------------------------------ strings */
/* java/lang/String: value [C, offset I, count I */
JObj *jstring_u16(const u16 *s, int n)
{
    JObj *str = jnew(jclass_find("java/lang/String"));
    JObj *arr = jnew_array_of("[C", n);
    if (n) memcpy(jarray_data(arr), s, n * 2);
    jfields(str)[0] = P2U(arr);
    jfields(str)[1] = 0;
    jfields(str)[2] = (u32)n;
    return str;
}

JObj *jstring_register(u32 ptr, u32 len)
{
    const u8 *p = U2P(const u8 *, ptr);
    u16 tmp[1024], *buf = tmp;
    u32 i;
    JObj *r;
    if (len == 0xffffffffu) { len = p[0] | (p[1] << 8); p += 2; }
    if (len > 1024) buf = (u16 *)malloc(len * 2);
    for (i = 0; i < len; i++) buf[i] = (u16)(p[i * 2] | (p[i * 2 + 1] << 8));
    r = jstring_u16(buf, (int)len);
    if (buf != tmp) free(buf);
    return r;
}

JObj *jstring_utf8(const char *s)
{
    u16 b[512];
    int n = 0;
    const u8 *p = (const u8 *)s;
    while (*p && n < 511) {
        u32 c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 31) << 6) | (p[0] & 63); p++; }
        b[n++] = (u16)c;
    }
    return jstring_u16(b, n);
}

int jstring_get(JObj *s, char *out, int max)
{
    JObj *arr;
    const u16 *d;
    int n, i, k = 0;
    out[0] = 0;
    if (!s) return 0;
    arr = U2P(JObj *, jfields(s)[0]);
    if (!arr) return 0;
    d = (const u16 *)jarray_data(arr) + jfields(s)[1];
    n = (int)jfields(s)[2];
    for (i = 0; i < n && k < max - 4; i++) {
        u16 c = d[i];
        if (c < 0x80) out[k++] = (char)c;
        else if (c < 0x800) { out[k++] = (char)(0xC0 | (c >> 6)); out[k++] = (char)(0x80 | (c & 63)); }
        else { out[k++] = (char)(0xE0 | (c >> 12)); out[k++] = (char)(0x80 | ((c >> 6) & 63)); out[k++] = (char)(0x80 | (c & 63)); }
    }
    out[k] = 0;
    return k;
}

/* ------------------------------------------------------------ platform classes */
#include "ktf_lcdui.inc"

static const NClass *spec_find(const char *name)
{
    int i;
    for (i = 0; specs[i].name; i++) if (!strcmp(specs[i].name, name)) return &specs[i];
    return NULL;
}

void java_boot(void)
{
    static const char *pre[] = { "java/lang/Object", "java/lang/String", "[Z", "[C", "[F", "[D", "[B", "[S", "[I", "[J", NULL };
    int i;
    nreg = 0; nmrec = 0;
    for (i = 0; pre[i]; i++) jclass_find(pre[i]);
}
