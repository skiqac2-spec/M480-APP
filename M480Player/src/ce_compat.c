/* runtime pieces FFmpeg expects from a C library that Windows CE lacks.
 * build_ffmpeg.sh marks every math function that the CE headers declare but the
 * system cannot link as present; they are all implemented here from the double
 * versions coredll has. (math.h is not included on purpose: some of these are
 * inline there.) */
#ifdef _WIN32_WCE
#include <windows.h>

double sin(double); double cos(double); double atan(double); double atan2(double, double);
double exp(double); double log(double); double log10(double); double pow(double, double);
double floor(double); double ceil(double); double fabs(double); double sqrt(double);
double _copysign(double, double);

int ce_errno;

long ce_clock(void) { return (long)GetTickCount(); }

double copysign(double x, double y) { return _copysign(x, y); }
double exp2(double x) { return pow(2.0, x); }
float exp2f(float x) { return (float)pow(2.0, x); }
float floorf(float x) { return (float)floor(x); }
/* not exported by every Windows Mobile coredll: keep them out of the import table */
float sqrtf(float x) { return (float)sqrt(x); }
double ldexp(double x, int e) { return x * pow(2.0, e); }
float ceilf(float x) { return (float)ceil(x); }
float sinf(float x) { return (float)sin(x); }
float cosf(float x) { return (float)cos(x); }
float atanf(float x) { return (float)atan(x); }
float atan2f(float y, float x) { return (float)atan2(y, x); }
float expf(float x) { return (float)exp(x); }
float powf(float x, float y) { return (float)pow(x, y); }
float log10f(float x) { return (float)log10(x); }
double log2(double x) { return log(x) * 1.4426950408889634; }
float log2f(float x) { return (float)(log(x) * 1.4426950408889634); }
float ldexpf(float x, int e) { return (float)ldexp(x, e); }
double cbrt(double x) { return x < 0 ? -pow(-x, 1.0 / 3.0) : pow(x, 1.0 / 3.0); }
float cbrtf(float x) { return (float)cbrt(x); }
double hypot(double x, double y) { return sqrt(x * x + y * y); }
double trunc(double x) { return x < 0 ? ceil(x) : floor(x); }
float truncf(float x) { return (float)trunc(x); }
double round(double x) { return x < 0 ? -floor(-x + 0.5) : floor(x + 0.5); }
float roundf(float x) { return (float)round(x); }
double rint(double x) { return floor(x + 0.5); }
long lrint(double x) { return (long)floor(x + 0.5); }
long lrintf(float x) { return (long)floor((double)x + 0.5); }
long long llrint(double x) { return (long long)floor(x + 0.5); }
long long llrintf(float x) { return (long long)floor((double)x + 0.5); }
/* Abramowitz & Stegun 7.1.26 (error < 1.5e-7) */
double erf(double x)
{
	double t, y, s = x < 0 ? -1.0 : 1.0;
	x = fabs(x);
	t = 1.0 / (1.0 + 0.3275911 * x);
	y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t * exp(-x * x);
	return s * y;
}

/* ARMv5 has no atomic instructions: gcc calls these helpers; use the CE kernel's interlocked ops */
unsigned int ce_atomic_fetch_add_4(volatile void *p, unsigned int v, int order) __asm__("__atomic_fetch_add_4");
unsigned int ce_atomic_fetch_sub_4(volatile void *p, unsigned int v, int order) __asm__("__atomic_fetch_sub_4");
unsigned int ce_atomic_fetch_add_4(volatile void *p, unsigned int v, int order)
{
	(void)order;
	return (unsigned int)InterlockedExchangeAdd((LONG *)p, (LONG)v);
}
unsigned int ce_atomic_fetch_sub_4(volatile void *p, unsigned int v, int order)
{
	(void)order;
	return (unsigned int)InterlockedExchangeAdd((LONG *)p, -(LONG)v);
}
#endif
