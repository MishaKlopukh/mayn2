#include "Vmayn_mp_soc.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef MAYN_SDL2
#include <SDL.h>
#endif

#ifndef MAYN_XLEN
#define MAYN_XLEN 32
#endif

#if MAYN_XLEN == 64
using word_t = uint64_t;
static inline word_t bswap_word(word_t v) { return __builtin_bswap64(v); }
#else
using word_t = uint32_t;
static inline word_t bswap_word(word_t v) { return __builtin_bswap32(v); }
#endif

struct SimSpiSd {
    FILE *fp = nullptr;
    uint8_t prev_sclk = 0, rx_sh = 0, tx_sh = 0xFF;
    int bit_cnt = 0, cmd_idx = 0, tx_len = 0, tx_pos = 0, rx_pos = 0;
    enum State { IDLE, CMD, RESP, DATA_WAIT, DATA_RX, DATA_CRC } state = IDLE;
    uint8_t cmd_buf[6] = {0}, tx_q[520], sec_buf[512];
    bool is_acmd = false;
    uint32_t cur_lba = 0;

    ~SimSpiSd() { close(); }

    void open(const char *path) {
        close();
        if (!path) return;
        fp = fopen(path, "r+b");
        if (!fp) fp = fopen(path, "w+b");
        if (!fp) perror(path);
    }

    void close() { if (fp) { fclose(fp); fp = nullptr; } }

    void q(uint8_t b) { if (tx_len < (int)sizeof(tx_q)) tx_q[tx_len++] = b; }

    void handle_cmd() {
        uint8_t cmd = cmd_buf[0] & 0x3F;
        uint32_t arg = ((uint32_t)cmd_buf[1] << 24) | ((uint32_t)cmd_buf[2] << 16) |
                       ((uint32_t)cmd_buf[3] << 8)  | cmd_buf[4];
        tx_len = 0; tx_pos = 0;
        if (is_acmd) {
            is_acmd = false;
            if (cmd == 41) { q(0x00); state = RESP; return; }
        }
        switch (cmd) {
            case 0:  q(0x01); state = RESP; break;
            case 8:  q(0x01); q(0x00); q(0x00); q(0x01); q(arg & 0xFF); state = RESP; break;
            case 55: is_acmd = true; q(0x01); state = RESP; break;
            case 58: q(0x00); q(0xC0); q(0xFF); q(0x80); q(0x00); state = RESP; break;
            case 17:
                cur_lba = arg;
                memset(sec_buf, 0, sizeof(sec_buf));
                if (fp && fseek(fp, (long)cur_lba * 512L, SEEK_SET) == 0)
                    (void)fread(sec_buf, 1, 512, fp);
                q(0x00); q(0xFE);
                for (int i = 0; i < 512; i++) q(sec_buf[i]);
                q(0xFF); q(0xFF);
                state = RESP; break;
            case 24:
                cur_lba = arg; rx_pos = 0; q(0x00); state = DATA_WAIT; break;
            default: q(0x00); state = RESP; break;
        }
    }

    void on_byte(uint8_t b) {
        if (state == DATA_WAIT) { if (b == 0xFE) { rx_pos = 0; state = DATA_RX; } return; }
        if (state == DATA_RX) {
            sec_buf[rx_pos++] = b;
            if (rx_pos >= 512) {
                if (fp && fseek(fp, (long)cur_lba * 512L, SEEK_SET) == 0) {
                    (void)fwrite(sec_buf, 1, 512, fp); fflush(fp);
                }
                rx_pos = 0; state = DATA_CRC;
            }
            return;
        }
        if (state == DATA_CRC) {
            if (++rx_pos >= 2) { tx_len = 0; tx_pos = 0; q(0x05); q(0xFF); state = RESP; }
            return;
        }
        if (cmd_idx == 0 && (b & 0xC0) == 0x40) { cmd_buf[cmd_idx++] = b; state = CMD; }
        else if (state == CMD) {
            cmd_buf[cmd_idx++] = b;
            if (cmd_idx >= 6) { cmd_idx = 0; handle_cmd(); }
        }
    }

    uint8_t tick(uint8_t cs_n, uint8_t sclk, uint8_t mosi) {
        if (cs_n) { prev_sclk = sclk; bit_cnt = 0; cmd_idx = 0; tx_sh = 0xFF; state = IDLE; return 1; }
        if (sclk && !prev_sclk) {
            rx_sh = (uint8_t)((rx_sh << 1) | (mosi & 1));
            if (++bit_cnt == 8) { bit_cnt = 0; on_byte(rx_sh); }
        }
        if (!sclk && prev_sclk) {
            if (bit_cnt == 0) {
                tx_sh = (tx_pos < tx_len) ? tx_q[tx_pos++] : 0xFF;
                if (tx_pos >= tx_len && state == RESP) state = IDLE;
            } else {
                tx_sh = (uint8_t)((tx_sh << 1) | 1);
            }
        }
        prev_sclk = sclk;
        return (tx_sh >> 7) & 1;
    }
};

struct SimDisplay {
    static constexpr int W = 640, H = 480;
    uint32_t fb[W * H];
    int x = 0, y = 0;
    uint8_t prev_de = 0, prev_vs = 1;
    uint32_t frames = 0;
#ifdef MAYN_SDL2
    SDL_Window *win = nullptr;
    SDL_Renderer *ren = nullptr;
    SDL_Texture *tex = nullptr;
#endif
    SimDisplay() { memset(fb, 0, sizeof(fb)); }
    void init_sdl() {
#ifdef MAYN_SDL2
        if (SDL_Init(SDL_INIT_VIDEO) == 0) {
            win = SDL_CreateWindow("mayn2 RTL (640x480)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN);
            ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : nullptr;
            tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H) : nullptr;
        }
#endif
    }
    void tick(uint8_t vsync, uint8_t de, uint8_t r, uint8_t g, uint8_t b) {
        if (!vsync && prev_vs) {
            y = 0; x = 0; frames++;
#ifdef MAYN_SDL2
            if (tex && ren) {
                SDL_UpdateTexture(tex, nullptr, fb, W * 4);
                SDL_RenderClear(ren);
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
                SDL_Event ev;
                while (SDL_PollEvent(&ev)) if (ev.type == SDL_QUIT) exit(0);
            }
#endif
        }
        if (de) {
            if (x < W && y < H) fb[y * W + x] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
            x++;
        } else if (prev_de) { x = 0; if (y < H) y++; }
        prev_de = de; prev_vs = vsync;
    }
    void write_ppm(const char *path) const {
        if (!path) return;
        FILE *f = fopen(path, "wb");
        if (!f) return;
        fprintf(f, "P6\n%d %d\n255\n", W, H);
        for (int i = 0; i < W * H; i++) {
            uint8_t rgb[3] = { (uint8_t)((fb[i] >> 16) & 0xFF), (uint8_t)((fb[i] >> 8) & 0xFF), (uint8_t)(fb[i] & 0xFF) };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
    ~SimDisplay() {
#ifdef MAYN_SDL2
        if (tex) SDL_DestroyTexture(tex);
        if (ren) SDL_DestroyRenderer(ren);
        if (win) SDL_DestroyWindow(win);
        SDL_Quit();
#endif
    }
};

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);

    const char *core_bins[4] = {nullptr, nullptr, nullptr, nullptr};
    const char *blk_path = nullptr;
    const char *fb_out = nullptr;
    uint64_t max_cycles = 200000000ULL;
    int verbose = 0;
    int use_sdl = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *colon = strchr(spec, ':');
            if (!colon) { fprintf(stderr, "Bad -c spec: %s\n", spec); return 1; }
            int cid = atoi(spec);
            if (cid < 0 || cid >= 4) { fprintf(stderr, "Core id out of range: %d\n", cid); return 1; }
            core_bins[cid] = colon + 1;
        } else if (strcmp(argv[i], "-B") == 0 && i + 1 < argc) {
            blk_path = argv[++i];
        } else if (strcmp(argv[i], "--fb-out") == 0 && i + 1 < argc) {
            fb_out = argv[++i];
        } else if (strcmp(argv[i], "--sdl") == 0) {
            use_sdl = 1;
        } else if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            max_cycles = strtoull(argv[++i], nullptr, 0);
        } else if (strcmp(argv[i], "-v") == 0) {
            verbose = 1;
        }
    }

    SimSpiSd sim_sd;
    if (blk_path) sim_sd.open(blk_path);

    SimDisplay disp;
    if (use_sdl) disp.init_sdl();

    Vmayn_mp_soc *dut = new Vmayn_mp_soc;
    dut->clk = 0;
    dut->pix_clk = 0;
    dut->rst_n = 0;
    dut->load_we = 0;
    dut->load_core = 0;
    dut->load_addr = 0;
    dut->load_wdata = 0;
    dut->uart_rx_data = 0;
    dut->ps2_clk = 1;
    dut->ps2_data = 1;
    dut->sd_miso = 1;
    dut->eth_tx_ready = 1;
    dut->eth_rx_valid = 0;
    dut->eth_rx_data = 0;
    dut->eth_rx_last = 0;

    // Load each core's binary while in reset
    for (int c = 0; c < 4; c++) {
        if (!core_bins[c]) continue;
        FILE *f = fopen(core_bins[c], "rb");
        if (!f) { perror(core_bins[c]); return 1; }
        word_t w = 0;
        uint32_t addr = 0;
        while (fread(&w, sizeof(word_t), 1, f) == 1 && addr < 65536) {
            dut->load_we = 1;
            dut->load_core = c;
            dut->load_addr = addr++;
            dut->load_wdata = bswap_word(w);
            dut->clk = 0; dut->pix_clk = 0; dut->eval();
            dut->clk = 1; dut->pix_clk = 1; dut->eval();
        }
        fclose(f);
    }
    dut->load_we = 0;

    // Release reset
    dut->clk = 0; dut->eval();
    dut->rst_n = 1;

    uint64_t cycles = 0;
    while (!dut->all_halted && cycles < max_cycles) {
        dut->clk = 0;
        dut->pix_clk = 0;
        dut->eval();

        if (dut->uart_rx_req) {
            int ch = getchar();
            dut->uart_rx_data = (ch == EOF) ? 0 : (uint8_t)ch;
            dut->eval();
        }

        if (dut->uart_tx_valid) {
            putchar((int)dut->uart_tx_data);
            fflush(stdout);
        }

        dut->clk = 1;
        dut->pix_clk = 1;
        dut->eval();

        dut->sd_miso = sim_sd.tick(dut->sd_cs_n, dut->sd_sclk, dut->sd_mosi);
        if (use_sdl || fb_out)
            disp.tick(dut->vid_vsync, dut->vid_de, dut->vid_r, dut->vid_g, dut->vid_b);
        cycles++;
    }

    if (fb_out) disp.write_ppm(fb_out);
    sim_sd.close();

    if (verbose) {
        fprintf(stderr, "MAYN%d 4-core RTL halted=%d cycles=%llu frames=%u\n",
                MAYN_XLEN, (int)dut->all_halted, (unsigned long long)cycles, disp.frames);
    }

    int status = dut->all_halted ? 0 : 1;
    delete dut;
    return status;
}
