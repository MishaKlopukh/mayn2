/* Fixed-Point Mandelbrot Fractal in C on MAYN Framebuffer Tile (0x800) */

void prints(int *s) {
    while (*s) {
        putc(*s);
        s = s + 1;
    }
}

void print_int(int n) {
    int buf[16];
    int i = 0;
    if (n == 0) { putc('0'); return; }
    if (n < 0) { putc('-'); n = -n; }
    while (n > 0) {
        buf[i] = (n % 10) + '0';
        n = n / 10;
        i += 1;
    }
    while (i > 0) {
        i -= 1;
        putc(buf[i]);
    }
}

int main() {
    int FB = 0x30000;
    int VRAM = FB + 0x100;
    mux_map(2, 0x800, 0);

    int t0 = cycles();
    int max_iter = 24;

    /* 8.8 fixed-point: x in [-2.2, 1.0], y in [-1.2, 1.2] */
    for (int py = 0; py < 192; py += 1) {
        int cy = -307 + (py * 614) / 192;
        for (int px = 0; px < 256; px += 1) {
            int cx = -563 + (px * 819) / 256;
            int zx = 0;
            int zy = 0;
            int iter = 0;
            while (iter < max_iter) {
                int zx2 = (zx * zx) >> 8;
                int zy2 = (zy * zy) >> 8;
                if (zx2 + zy2 > 1024) break;
                int nzy = ((zx * zy) >> 7) + cy;
                zx = zx2 - zy2 + cx;
                zy = nzy;
                iter += 1;
            }
            int col = 0;
            if (iter < max_iter) {
                int r = (iter * 11) & 255;
                int g = (iter * 23) & 255;
                int b = (64 + iter * 8) & 255;
                col = (r << 16) | (g << 8) | b;
            }
            poke(VRAM + (py << 8) + px, col);
        }
    }

    /* Overlay title using hardware 8x8 font blitter */
    poke(FB + 8, 0xFFFFFF);     /* fg = white */
    poke(FB + 9, 0x01000000);   /* bg = transparent */
    poke(FB + 4, 6);            /* x = 6 */
    poke(FB + 5, 6);            /* y = 6 */
    int *title = "MAYN-CC Mandelbrot";
    while (*title) {
        poke(FB + 10, *title);
        poke(FB + 2, 4);        /* DRAW_CHAR */
        title = title + 1;
    }

    poke(FB + 2, 1);            /* PRESENT */

    int dt = cycles() - t0;
    prints("Mandelbrot (256x192) rendered in ");
    print_int(dt);
    prints(" cycles\n");
    return 0;
}
