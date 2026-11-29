/* PNG 저장 (miniz 의 tdefl 로 압축) */
#include "miniz/miniz.h"
#include "png.h"

/* rgb: 3바이트씩 (R,G,B). 돌려받은 메모리는 png_free 로 */
void *png_make(const unsigned char *rgb, int w, int h, size_t *len)
{
    return tdefl_write_image_to_png_file_in_memory_ex(rgb, w, h, 3, len, 3, MZ_FALSE);
}
void png_free(void *p) { mz_free(p); }
