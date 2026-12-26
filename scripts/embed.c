// Convert UTF-8 library source into a portable initializer (no Python at build time).
#include <stdio.h>
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    FILE *src = fopen(argv[1], "rb");
    if (!src) return 1;
    FILE *out = fopen(argv[2], "wb");
    if (!out) { fclose(src); return 1; }
    int ch, n = 0;
    while ((ch = getc(src)) != EOF) {
        fprintf(out, "%d,", ch);
        if (++n % 24 == 0) fputc('\n', out);
    }
    fputs("0\n", out);
    int bad = ferror(src) || ferror(out);
    fclose(src);
    return fclose(out) || bad;
}
