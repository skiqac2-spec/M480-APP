/* net.c 가 압축된(gzip/deflate) 응답을 풀 때 쓰는 stb_image 의 zlib 부분 */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_ONLY_PNG
#include "stb_image.h"
