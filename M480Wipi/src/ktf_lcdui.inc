/* included by ktf_java.c: java.lang + org.kwis.msp.lcdui for Clets */

KtfLcd L;

#define A(i) (args[i])
#define OBJ(i) U2P(JObj *, args[i])
#define RET(v) return (u64)(u32)(v)

/* per-card geometry (cards are AOT objects; keep our data on the side) */
typedef struct CardInfo { JObj *o; int x, y, w, h, transparent; } CardInfo;
static CardInfo cinfo[32];
static int ncinfo;

static CardInfo *card_info(JObj *o)
{
    int i;
    for (i = 0; i < ncinfo; i++) if (cinfo[i].o == o) return &cinfo[i];
    if (ncinfo < 32) {
        CardInfo *c = &cinfo[ncinfo++];
        c->o = o; c->x = 0; c->y = 0; c->w = L.w; c->h = L.h; c->transparent = 0;
        return c;
    }
    return &cinfo[0];
}

/* ---- java.lang.Object */
static u64 obj_init(u32 *args) { (void)args; return 0; }
static u64 obj_equals(u32 *args) { RET(A(0) == A(1)); }
static u64 obj_hash(u32 *args) { RET(A(0) >> 3); }
static u64 obj_tostring(u32 *args) { char b[200]; snprintf(b, sizeof b, "%s@%x", jclass_name(OBJ(0)->cls), A(0)); RET(P2U(jstring_utf8(b))); }
static u64 obj_nop(u32 *args) { (void)args; return 0; }
static u64 obj_getclass(u32 *args) { (void)args; RET(0); }

static const NMeth m_object[] = {
    { "<init>", "()V", 0, obj_init }, { "equals", "(Ljava/lang/Object;)Z", 0, obj_equals },
    { "hashCode", "()I", 0, obj_hash }, { "toString", "()Ljava/lang/String;", 0, obj_tostring },
    { "getClass", "()Ljava/lang/Class;", ACC_PUBLIC | ACC_FINAL, obj_getclass },
    { "notify", "()V", 0, obj_nop }, { "notifyAll", "()V", 0, obj_nop },
    { "wait", "()V", 0, obj_nop }, { "wait", "(J)V", 0, obj_nop }, { "wait", "(JI)V", 0, obj_nop },
    { NULL } };

/* ---- java.lang.String */
static int str_len(JObj *s) { return s ? (int)jfields(s)[2] : 0; }
static const u16 *str_chars(JObj *s) { return (const u16 *)jarray_data(U2P(JObj *, jfields(s)[0])) + jfields(s)[1]; }
static u64 str_tostring(u32 *args) { RET(A(0)); }
static u64 str_length(u32 *args) { RET(str_len(OBJ(0))); }
static u64 str_charat(u32 *args) { JObj *s = OBJ(0); int i = (int)A(1); RET(i >= 0 && i < str_len(s) ? str_chars(s)[i] : 0); }
static u64 str_equals(u32 *args)
{
    JObj *a = OBJ(0), *b = OBJ(1);
    if (a == b) RET(1);
    if (!b || b->cls != a->cls || str_len(a) != str_len(b)) RET(0);
    RET(!memcmp(str_chars(a), str_chars(b), str_len(a) * 2));
}
static u64 str_hash(u32 *args) { JObj *s = OBJ(0); u32 h = 0; int i, n = str_len(s); const u16 *c = str_chars(s); for (i = 0; i < n; i++) h = h * 31 + c[i]; RET(h); }
static u64 str_init_chars(u32 *args) /* <init>([C) */
{
    JObj *s = OBJ(0), *a = OBJ(1);
    JObj *arr = jnew_array_of("[C", jarray_len(a));
    memcpy(jarray_data(arr), jarray_data(a), jarray_len(a) * 2);
    jfields(s)[0] = P2U(arr); jfields(s)[1] = 0; jfields(s)[2] = (u32)jarray_len(a);
    return 0;
}
static u64 str_init_empty(u32 *args) { JObj *s = OBJ(0); jfields(s)[0] = P2U(jnew_array_of("[C", 0)); return 0; }

static const NMeth m_string[] = {
    { "<init>", "()V", 0, str_init_empty }, { "<init>", "([C)V", 0, str_init_chars },
    { "toString", "()Ljava/lang/String;", 0, str_tostring }, { "length", "()I", 0, str_length },
    { "charAt", "(I)C", 0, str_charat }, { "equals", "(Ljava/lang/Object;)Z", 0, str_equals },
    { "hashCode", "()I", 0, str_hash }, { NULL } };
static const NField f_string[] = { { "value", "[C", ACC_PRIVATE }, { "offset", "I", ACC_PRIVATE }, { "count", "I", ACC_PRIVATE }, { NULL } };

/* ---- Throwable */
static u64 thr_init_msg(u32 *args) { jfields(OBJ(0))[0] = A(1); return 0; }
static u64 thr_getmsg(u32 *args) { RET(jfields(OBJ(0))[0]); }
static u64 thr_print(u32 *args) { char b[200]; jstring_get(U2P(JObj *, jfields(OBJ(0))[0]), b, sizeof b); klog("ktf: printStackTrace %s: %s", jclass_name(OBJ(0)->cls), b); return 0; }
static const NMeth m_throwable[] = {
    { "<init>", "()V", 0, obj_init }, { "<init>", "(Ljava/lang/String;)V", 0, thr_init_msg },
    { "getMessage", "()Ljava/lang/String;", 0, thr_getmsg }, { "printStackTrace", "()V", 0, thr_print }, { NULL } };
static const NField f_throwable[] = { { "message", "Ljava/lang/String;", ACC_PRIVATE }, { NULL } };
static const NMeth m_exc[] = { { "<init>", "()V", 0, obj_init }, { "<init>", "(Ljava/lang/String;)V", 0, thr_init_msg }, { NULL } };

/* ---- org.kwis.msp.lcdui.Jlet */
static u64 jlet_init(u32 *args) { if (!L.jlet) L.jlet = OBJ(0); return 0; }
static u64 jlet_active(u32 *args) { (void)args; RET(P2U(L.jlet)); }
static u64 jlet_from_pid(u32 *args) { (void)args; RET(P2U(L.jlet)); }
static u64 jlet_set_active(u32 *args) { L.jlet = OBJ(0); return 0; }
static u64 jlet_prop(u32 *args)
{
    char key[128];
    const char *v;
    jstring_get(OBJ(1), key, sizeof key);
    v = ktf_app_property(key);
    klog("ktf: getAppProperty(%s) = %s", key, v ? v : "(null)");
    RET(v ? P2U(jstring_utf8(v)) : 0);
}
static u64 jlet_destroyed(u32 *args) { (void)args; klog("ktf: notifyDestroyed"); L.quit = 1; return 0; }
static u64 jlet_eventq(u32 *args) { (void)args; if (!L.eventq) L.eventq = jnew(jclass_find("org/kwis/msp/lcdui/EventQueue")); RET(P2U(L.eventq)); }
static u64 jlet_pid(u32 *args) { (void)args; RET(1); }
static u64 ret0(u32 *args) { (void)args; return 0; }
static u64 ret1(u32 *args) { (void)args; RET(1); }

static const NMeth m_jlet[] = {
    { "<init>", "()V", 0, jlet_init },
    { "getActiveJlet", "()Lorg/kwis/msp/lcdui/Jlet;", ACC_PUBLIC | ACC_STATIC, jlet_active },
    { "getCurrentJlet", "()Lorg/kwis/msp/lcdui/Jlet;", ACC_PUBLIC | ACC_STATIC, jlet_active },
    { "getJletFromPID", "(I)Lorg/kwis/msp/lcdui/Jlet;", ACC_PUBLIC | ACC_STATIC, jlet_from_pid },
    { "setActiveJlet", "(Lorg/kwis/msp/lcdui/Jlet;)V", ACC_PUBLIC | ACC_STATIC, jlet_set_active },
    { "getAppProperty", "(Ljava/lang/String;)Ljava/lang/String;", 0, jlet_prop },
    { "notifyDestroyed", "()V", 0, jlet_destroyed },
    { "notifyPaused", "()V", 0, ret0 }, { "requestResumed", "()V", 0, ret0 },
    { "getEventQueue", "()Lorg/kwis/msp/lcdui/EventQueue;", 0, jlet_eventq },
    { "getCurrentProgramID", "()I", ACC_PUBLIC | ACC_STATIC, jlet_pid },
    { "startApp", "([Ljava/lang/String;)V", ACC_PUBLIC | ACC_ABSTRACT, ret0 },
    { "pauseApp", "()V", ACC_PUBLIC | ACC_ABSTRACT, ret0 },
    { "resumeApp", "()V", ACC_PUBLIC | ACC_ABSTRACT, ret0 },
    { "destroyApp", "(Z)V", ACC_PUBLIC | ACC_ABSTRACT, ret0 },
    { "hasPluginJlet", "()Z", 0, ret0 },
    { "addPluginJlet", "(ILorg/kwis/msp/lcdui/PluginJlet;)V", 0, ret0 },
    { "removePluginJlet", "(I)V", 0, ret0 },
    { "getPluginJletFromPID", "(I)Lorg/kwis/msp/lcdui/PluginJlet;", 0, ret0 },
    { "removeAllResource", "(I)V", 0, ret0 },
    { NULL } };

/* ---- Display */
static JObj *display_obj(void)
{
    if (!L.display) {
        L.display = jnew(jclass_find("org/kwis/msp/lcdui/Display"));
    }
    return L.display;
}
static u64 disp_get(u32 *args) { (void)args; RET(P2U(display_obj())); }
static u64 disp_push(u32 *args)
{
    JObj *c = OBJ(1);
    int i;
    for (i = 0; i < L.ncards; i++) if (L.cards[i] == c) return 0;
    if (L.ncards < 16) L.cards[L.ncards++] = c;
    klog("ktf: pushCard %s (%d)", jclass_name(c->cls), L.ncards);
    L.repaint = 1;
    jcall_virtual(c, "showNotify", "(Z)V", 1, 1);
    return 0;
}
static u64 disp_pop(u32 *args) { (void)args; if (L.ncards) L.ncards--; L.repaint = 1; return 0; }
static u64 disp_remove_all(u32 *args) { (void)args; L.ncards = 0; return 0; }
static u64 disp_top(u32 *args) { (void)args; RET(L.ncards ? P2U(L.cards[L.ncards - 1]) : 0); }
static u64 disp_w(u32 *args) { (void)args; RET(L.w); }
static u64 disp_h(u32 *args) { (void)args; RET(L.h); }
static u64 disp_add_listener(u32 *args) { L.listener = OBJ(1); return 0; }

static const NMeth m_display[] = {
    { "getDisplay", "(Ljava/lang/String;)Lorg/kwis/msp/lcdui/Display;", ACC_PUBLIC | ACC_STATIC, disp_get },
    { "getDefaultDisplay", "()Lorg/kwis/msp/lcdui/Display;", ACC_PUBLIC | ACC_STATIC, disp_get },
    { "pushCard", "(Lorg/kwis/msp/lcdui/Card;)V", 0, disp_push },
    { "popCard", "()V", 0, disp_pop },
    { "removeAllCards", "()V", 0, disp_remove_all },
    { "getTopCard", "()Lorg/kwis/msp/lcdui/Card;", 0, disp_top },
    { "getWidth", "()I", 0, disp_w }, { "getHeight", "()I", 0, disp_h },
    { "addJletEventListener", "(Lorg/kwis/msp/lcdui/JletEventListener;)V", 0, disp_add_listener },
    { NULL } };

/* ---- Card */
static void card_geom(JObj *o, int x, int y, int w, int h) { CardInfo *c = card_info(o); c->x = x; c->y = y; c->w = w; c->h = h; }
static u64 card_init0(u32 *args) { card_geom(OBJ(0), 0, 0, L.w, L.h); return 0; }
static u64 card_init_xywh(u32 *args) { card_geom(OBJ(0), (int)A(2), (int)A(3), (int)A(4), (int)A(5)); return 0; }
static u64 card_init_xywh_t(u32 *args) { card_geom(OBJ(0), (int)A(2), (int)A(3), (int)A(4), (int)A(5)); card_info(OBJ(0))->transparent = (int)A(6); return 0; }
static u64 card_w(u32 *args) { RET(card_info(OBJ(0))->w); }
static u64 card_h(u32 *args) { RET(card_info(OBJ(0))->h); }
static u64 card_x(u32 *args) { RET(card_info(OBJ(0))->x); }
static u64 card_y(u32 *args) { RET(card_info(OBJ(0))->y); }
static u64 card_repaint(u32 *args) { (void)args; L.repaint = 1; return 0; }
static u64 card_service(u32 *args) { (void)args; if (L.repaint && !L.painting) ktf_paint_now(); return 0; }
static u64 card_shown(u32 *args) { RET(L.ncards && L.cards[L.ncards - 1] == OBJ(0)); }
static u64 card_set_tr(u32 *args) { card_info(OBJ(0))->transparent = (int)A(1); return 0; }
static u64 card_is_tr(u32 *args) { RET(card_info(OBJ(0))->transparent); }
static u64 card_resize(u32 *args) { CardInfo *c = card_info(OBJ(0)); c->w = (int)A(1); c->h = (int)A(2); return 0; }
static u64 card_move(u32 *args) { CardInfo *c = card_info(OBJ(0)); c->x = (int)A(1); c->y = (int)A(2); return 0; }
static u64 card_display(u32 *args) { (void)args; RET(P2U(display_obj())); }

static const NMeth m_card[] = {
    { "<init>", "()V", 0, card_init0 },
    { "<init>", "(Lorg/kwis/msp/lcdui/Display;)V", 0, card_init0 },
    { "<init>", "(Lorg/kwis/msp/lcdui/Display;IIII)V", 0, card_init_xywh },
    { "<init>", "(Lorg/kwis/msp/lcdui/Display;IIIIZ)V", 0, card_init_xywh_t },
    { "<init>", "(I)V", 0, card_init0 },
    { "<init>", "(IZ)V", 0, card_init0 },
    { "getWidth", "()I", 0, card_w }, { "getHeight", "()I", 0, card_h },
    { "getX", "()I", 0, card_x }, { "getY", "()I", 0, card_y },
    { "repaint", "()V", 0, card_repaint }, { "repaint", "(IIII)V", 0, card_repaint },
    { "serviceRepaints", "()V", 0, card_service },
    { "isShown", "()Z", 0, card_shown },
    { "setTransparent", "(Z)V", 0, card_set_tr }, { "isTransparent", "()Z", 0, card_is_tr },
    { "paint", "(Lorg/kwis/msp/lcdui/Graphics;)V", 0, ret0 },
    { "keyNotify", "(II)Z", 0, ret0 },
    { "pointerNotify", "(III)Z", 0, ret0 },
    { "inputDevNotify", "(III)Z", 0, ret0 },
    { "showNotify", "(Z)V", 0, ret0 },
    { "layout", "()V", 0, ret0 }, { "layout0", "()V", 0, ret0 },
    { "resize", "(II)V", 0, card_resize }, { "move", "(II)V", 0, card_move },
    { "getDisplay", "()Lorg/kwis/msp/lcdui/Display;", 0, card_display },
    { NULL } };

/* ---- Graphics (only geometry; Clets draw through WIPI-C) */
static u64 g_clipx(u32 *args) { (void)args; RET(L.clip[0]); }
static u64 g_clipy(u32 *args) { (void)args; RET(L.clip[1]); }
static u64 g_clipw(u32 *args) { (void)args; RET(L.clip[2]); }
static u64 g_cliph(u32 *args) { (void)args; RET(L.clip[3]); }
static const NMeth m_graphics[] = {
    { "getClipX", "()I", 0, g_clipx }, { "getClipY", "()I", 0, g_clipy },
    { "getClipWidth", "()I", 0, g_clipw }, { "getClipHeight", "()I", 0, g_cliph },
    { "getWidth", "()I", 0, disp_w }, { "getHeight", "()I", 0, disp_h },
    { NULL } };

/* ---- EventQueue */
static const NMeth m_eventq[] = {
    { "<init>", "()V", 0, obj_init },
    { "handleInput", "(III)V", 0, ret0 },
    { "notifyEvent", "(III)V", 0, ret0 },
    { "notifyPluginEvent", "(III)V", 0, ret0 },
    { NULL } };
static const NField f_eventq[] = {
    { "KEY_PRESSED", "I", ACC_PUBLIC | ACC_STATIC | ACC_FINAL }, { "KEY_RELEASED", "I", ACC_PUBLIC | ACC_STATIC | ACC_FINAL },
    { NULL } };

static const NMeth m_iface[] = { { NULL } };

static const NClass specs[] = {
    { "java/lang/Object", NULL, ACC_PUBLIC, m_object, NULL, { NULL } },
    { "java/lang/String", "java/lang/Object", ACC_PUBLIC | ACC_FINAL, m_string, f_string, { NULL } },
    { "java/lang/Class", "java/lang/Object", ACC_PUBLIC | ACC_FINAL, NULL, NULL, { NULL } },
    { "java/lang/Throwable", "java/lang/Object", ACC_PUBLIC, m_throwable, f_throwable, { NULL } },
    { "java/lang/Exception", "java/lang/Throwable", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/Error", "java/lang/Throwable", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/RuntimeException", "java/lang/Exception", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/ArithmeticException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/ArrayIndexOutOfBoundsException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/ArrayStoreException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/ClassCastException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/NegativeArraySizeException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/NullPointerException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/IllegalArgumentException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "java/lang/InterruptedException", "java/lang/Exception", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "org/kwis/msf/core/ProgramExitException", "java/lang/RuntimeException", ACC_PUBLIC, m_exc, NULL, { NULL } },
    { "org/kwis/msp/lcdui/Jlet", "java/lang/Object", ACC_PUBLIC | ACC_ABSTRACT, m_jlet, NULL, { NULL } },
    { "org/kwis/msp/lcdui/PluginJlet", "org/kwis/msp/lcdui/Jlet", ACC_PUBLIC | ACC_ABSTRACT, NULL, NULL, { NULL } },
    { "org/kwis/msp/lcdui/Display", "java/lang/Object", ACC_PUBLIC, m_display, NULL, { NULL } },
    { "org/kwis/msp/lcdui/Card", "java/lang/Object", ACC_PUBLIC, m_card, NULL, { NULL } },
    { "org/kwis/msp/lcdui/Graphics", "java/lang/Object", ACC_PUBLIC, m_graphics, NULL, { NULL } },
    { "org/kwis/msp/lcdui/EventQueue", "java/lang/Object", ACC_PUBLIC, m_eventq, f_eventq, { NULL } },
    { "org/kwis/msp/lcdui/JletEventListener", "java/lang/Object", ACC_PUBLIC | ACC_INTERFACE | ACC_ABSTRACT, m_iface, NULL, { NULL } },
    { NULL } };
