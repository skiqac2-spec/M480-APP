/* JNI glue between com.m480.emu.NativeCore and frontend.c.
 * Every call is made from the single emulation thread (see EmuThread.java). */
#include <jni.h>
#include <string.h>
#include "frontend.h"

#define FN(name) Java_com_m480_emu_NativeCore_##name

static void *g_video; /* direct ByteBuffer, 240*160*2 bytes */

static const char *jstr(JNIEnv *env, jstring s) { return s ? (*env)->GetStringUTFChars(env, s, NULL) : NULL; }
static void jfree(JNIEnv *env, jstring s, const char *c) { if (s && c) (*env)->ReleaseStringUTFChars(env, s, c); }

JNIEXPORT void JNICALL FN(init)(JNIEnv *env, jclass cls, jstring sysdir)
{
  const char *d = jstr(env, sysdir);
  fe_init(d);
  jfree(env, sysdir, d);
}

JNIEXPORT void JNICALL FN(setOption)(JNIEnv *env, jclass cls, jstring k, jstring v)
{
  const char *a = jstr(env, k), *b = jstr(env, v);
  if (a && b) fe_set_option(a, b);
  jfree(env, k, a);
  jfree(env, v, b);
}

JNIEXPORT jint JNICALL FN(loadFd)(JNIEnv *env, jclass cls, jint fd) { return fe_load(fd, NULL); }

JNIEXPORT jint JNICALL FN(loadPath)(JNIEnv *env, jclass cls, jstring path)
{
  const char *p = jstr(env, path);
  int r = fe_load(-1, p);
  jfree(env, path, p);
  return r;
}

JNIEXPORT void JNICALL FN(unload)(JNIEnv *env, jclass cls) { fe_unload(); }
JNIEXPORT void JNICALL FN(reset)(JNIEnv *env, jclass cls) { fe_reset(); }

JNIEXPORT void JNICALL FN(setVideoBuffer)(JNIEnv *env, jclass cls, jobject buf)
{
  g_video = buf ? (*env)->GetDirectBufferAddress(env, buf) : NULL;
}

/* Runs one frame.  Copies the picture into the video buffer when wanted and
 * the produced sound into audio[] (stereo shorts).  Returns sound frames. */
JNIEXPORT jint JNICALL FN(runFrame)(JNIEnv *env, jclass cls, jint mask, jshortArray audio, jboolean video)
{
  jint n = 0;
  fe_set_input((uint32_t)mask);
  fe_run_frame();
  if (video && g_video)
    memcpy(g_video, fe_frame(), FE_W * FE_H * 2);
  if (audio) {
    jsize cap = (*env)->GetArrayLength(env, audio) / 2;
    jshort *a = (*env)->GetShortArrayElements(env, audio, NULL);
    if (a) {
      n = fe_audio_take(a, cap);
      (*env)->ReleaseShortArrayElements(env, audio, a, 0);
    }
  } else {
    fe_audio_clear();
  }
  return n;
}

JNIEXPORT jdouble JNICALL FN(fps)(JNIEnv *env, jclass cls) { return fe_fps(); }
JNIEXPORT jdouble JNICALL FN(sampleRate)(JNIEnv *env, jclass cls) { return fe_sample_rate(); }

#define PATHFN(jname, cfn)                                                   \
  JNIEXPORT jint JNICALL FN(jname)(JNIEnv *env, jclass cls, jstring path)    \
  {                                                                          \
    const char *p = jstr(env, path);                                         \
    int r = p ? cfn(p) : -1;                                                 \
    jfree(env, path, p);                                                     \
    return r;                                                                \
  }
PATHFN(sramLoad, fe_sram_load)
PATHFN(sramSave, fe_sram_save)
PATHFN(stateSave, fe_state_save)
PATHFN(stateLoad, fe_state_load)

JNIEXPORT jstring JNICALL FN(lastMessage)(JNIEnv *env, jclass cls)
{
  return (*env)->NewStringUTF(env, fe_last_message());
}
