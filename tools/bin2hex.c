/*
 * bin2hex.c - Convert MAYN big-endian .bin images to Verilog $readmemh .hex
 * Usage: bin2hex [-32|-64] <input.bin> <output.hex>
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    int bits = 64;
    int argi = 1;
    if (argi < argc && strcmp(argv[argi], "-32") == 0) { bits = 32; argi++; }
    else if (argi < argc && strcmp(argv[argi], "-64") == 0) { bits = 64; argi++; }

    if (argc - argi != 2) {
        fprintf(stderr, "Usage: %s [-32|-64] <input.bin> <output.hex>\n", argv[0]);
        return 1;
    }

    FILE *in = fopen(argv[argi], "rb");
    if (!in) { perror(argv[argi]); return 1; }
    FILE *out = fopen(argv[argi + 1], "w");
    if (!out) { perror(argv[argi + 1]); fclose(in); return 1; }

    size_t count = 0;
    if (bits == 32) {
        uint8_t b[4];
        while (fread(b, 1, 4, in) == 4) {
            uint32_t w = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
                         ((uint32_t)b[2] << 8)  | (uint32_t)b[3];
            fprintf(out, "%08X\n", w);
            count++;
        }
    } else {
        uint8_t b[8];
        while (fread(b, 1, 8, in) == 8) {
            uint64_t w = ((uint64_t)b[0] << 56) | ((uint64_t)b[1] << 48) |
                         ((uint64_t)b[2] << 40) | ((uint64_t)b[3] << 32) |
                         ((uint64_t)b[4] << 24) | ((uint64_t)b[5] << 16) |
                         ((uint64_t)b[6] << 8)  | (uint64_t)b[7];
            fprintf(out, "%016llX\n", (unsigned long long)w);
            count++;
        }
    }

    fclose(in);
    fclose(out);
    fprintf(stderr, "bin2hex: wrote %zu %d-bit words to %s\n", count, bits, argv[argi + 1]);
    return 0;
}
