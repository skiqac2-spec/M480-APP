/* x86 PC self-test: KTF native games need an ARM CPU, so they are stubbed out here */
#include "../src/ktf.h"
#include <stdio.h>
#include <string.h>
void (*ktf_log_hook)(const char *s);
int ktf_open(KtfGame *g, const char *path, char *err, int errmax) { (void)g; (void)path; snprintf(err, errmax, "KTF C 게임은 ARM 기기에서만 실행됩니다"); return 0; }
int ktf_start(KtfGame *g, Surf *s, char *err, int errmax) { (void)g; (void)s; snprintf(err, errmax, "ARM only"); return 0; }
int ktf_step(void) { return 0; }
int ktf_idle_ms(void) { return 100; }
void ktf_key(int down, int k) { (void)down; (void)k; }
void ktf_pointer(int t, int x, int y) { (void)t; (void)x; (void)y; }
void ktf_pause(int p) { (void)p; }
void ktf_quit(void) {}
void ktf_set_sound(int on) { (void)on; }
void ktf_close(KtfGame *g) { (void)g; }
void ktf_request_repaint(void) {}
const char *ktf_fail_message(void) { return ""; }
