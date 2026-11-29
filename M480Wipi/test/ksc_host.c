/* CP949 -> UTF-16 for the KTF PC test (str.c provides it in the full build) */
#include "../src/types.h"
#include "../src/ksc_table.h"
int ksc_to_u16(const u8 *in, int n, u16 *out)
{
    int i = 0, o = 0;
    while (i < n) {
        u8 c = in[i];
        if (c < 0x80) { out[o++] = c; i++; continue; }
        if (c >= 0x81 && c <= 0xFE && i + 1 < n && in[i + 1] >= 0x41 && in[i + 1] <= 0xFE) {
            u16 u = ksc_tab[c - 0x81][in[i + 1] - 0x41];
            out[o++] = u ? u : 0xFFFD;
            i += 2;
            continue;
        }
        out[o++] = 0xFFFD;
        i++;
    }
    return o;
}
