// Synthesizable MAYN Framebuffer Display & 2D Blitter Tile (Tile 0x800)
// Register-compatible with emu/mod_fb.c:
//   0x00: FB_WIDTH  (R)   = 256
//   0x01: FB_HEIGHT (R)   = 192
//   0x02: FB_CTRL   (W)   = 1:PRESENT, 2:CLEAR, 3:FILL_RECT
//   0x03: FB_FRAME  (R)   = Presented frame counter
//   0x04: FB_X      (R/W) = Blitter X (0..255)
//   0x05: FB_Y      (R/W) = Blitter Y (0..191)
//   0x06: FB_W      (R/W) = Blitter W
//   0x07: FB_H      (R/W) = Blitter H
//   0x08: FB_COLOR  (R/W) = 24-bit 0x00RRGGBB foreground color
//   0x09: FB_BG     (R/W) = 24-bit 0x00RRGGBB background color
//   0x0A: FB_CHAR   (R/W) = Character register (auto-advances FB_X += 8 on cmd 4)
//   0x0100..0xC0FF: Direct 256x192 pixel VRAM (stored as 8-bit RGB332 in 48KB BRAM)
//
// Video scanout: 640x480 @ 60Hz (25.175/25 MHz pix_clk), 2x integer upscale of
// 256x192 -> 512x384 centered in 640x480 with hsync/vsync/de/r/g/b outputs.

module mayn_fb #(
    parameter int XLEN       = 32,
    parameter int COLOR_BITS = 8,   // 8=RGB332, 16=RGB565, 24=RGB888
    parameter int FB_W_PX    = 256, // Hardware max width  (256 or 640)
    parameter int FB_H_PX    = 192  // Hardware max height (192 or 480)
) (
    input  logic            clk,
    input  logic            rst_n,

    // MAYN Tile Bus Interface (Tile 0x800)
    input  logic            req,
    input  logic            we,
    input  logic [15:0]     offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready,

    // Video Scanout Interface (640x480 @ 60Hz timing, pixel clock domain = pix_clk)
    input  logic            pix_clk,
    output logic            vid_hsync,
    output logic            vid_vsync,
    output logic            vid_de,
    output logic [7:0]      vid_r,
    output logic [7:0]      vid_g,
    output logic [7:0]      vid_b
);
    localparam int FB_PIXELS  = FB_W_PX * FB_H_PX;

    // Convert 24-bit 0x00RRGGBB <-> COLOR_BITS (8=RGB332, 16=RGB565, 24=RGB888)
    /* verilator lint_off UNUSEDSIGNAL */
    function automatic logic [23:0] pack_rgb24(input logic [23:0] c);
        if (COLOR_BITS == 24)      pack_rgb24 = c;
        else if (COLOR_BITS == 16) pack_rgb24 = {8'd0, c[23:19], c[15:10], c[7:3]};
        else                       pack_rgb24 = {16'd0, c[23:21], c[15:13], c[7:6]};
    endfunction

    function automatic logic [23:0] unpack_rgb24(input logic [23:0] p);
        if (COLOR_BITS == 24)      unpack_rgb24 = p;
        else if (COLOR_BITS == 16) unpack_rgb24 = {p[15:11], p[15:13], p[10:5], p[10:9], p[4:0], p[4:2]};
        else                       unpack_rgb24 = {p[7:5], p[7:5], p[7:6], p[4:2], p[4:2], p[4:3], p[1:0], p[1:0], p[1:0], p[1:0]};
    endfunction
    /* verilator lint_on UNUSEDSIGNAL */

    /* verilator lint_off UNUSEDSIGNAL */
    wire [23:0] wdata_px24 = pack_rgb24(wdata[23:0]);
    wire [23:0] fg_px24    = pack_rgb24(reg_color);
    wire [23:0] bg_px24    = pack_rgb24(reg_bg[23:0]);
    /* verilator lint_on UNUSEDSIGNAL */
    wire [COLOR_BITS-1:0] wdata_px = wdata_px24[COLOR_BITS-1:0];
    wire [COLOR_BITS-1:0] fg_px    = fg_px24[COLOR_BITS-1:0];
    wire [COLOR_BITS-1:0] bg_px    = bg_px24[COLOR_BITS-1:0];

    /* verilator lint_off UNUSEDSIGNAL */
    wire _unused_wdata = &{1'b0, wdata};
    /* verilator lint_on UNUSEDSIGNAL */

    // Dual-port VRAM (48 KB @ 8b, 96 KB @ 16b, or 144 KB @ 24b truecolor)
    logic [COLOR_BITS-1:0] vram [0:FB_PIXELS-1];

    // 8x8 ASCII Bitmap Font ROM (0x20..0x7F, 768 bytes -> 1 BRAM)
    logic [7:0] font_rom [0:767];
    initial $readmemh("rtl/font8x8.hex", font_rom);

    // Control registers
    logic [31:0] frame_count;
    logic [10:0] reg_x, reg_y, reg_w, reg_h;
    logic [10:0] reg_mode_w, reg_mode_h;
    logic [23:0] reg_color;
    logic [24:0] reg_bg;
    logic [7:0]  reg_char;

    // Hardware 2D Blitter FSM (CLEAR / FILL_RECT / DRAW_CHAR at 1 pixel/cycle)
    typedef enum logic [1:0] {
        BLIT_IDLE  = 2'd0,
        BLIT_CLEAR = 2'd1,
        BLIT_RECT  = 2'd2,
        BLIT_CHAR  = 2'd3
    } blit_t;
    blit_t       blit_st;
    logic [15:0] blit_idx;
    logic [10:0]           blit_dx, blit_dy;
    logic [COLOR_BITS-1:0] blit_col, blit_bg;
    logic [6:0]            blit_glyph;

    wire is_vram  = (offset >= 16'h0100) && (offset < (16'h0100 + 16'(FB_PIXELS)));
    wire [15:0] cpu_vram_addr = offset - 16'h0100;

    // Port A VRAM mux (blitter or CPU)
    logic                  vram_a_we;
    logic [15:0]           vram_a_addr;
    logic [COLOR_BITS-1:0] vram_a_wdata;
    logic [COLOR_BITS-1:0] vram_a_q;
    logic        vram_rd_valid;
    logic [15:0] vram_rd_addr_q;

    wire [10:0] rect_px = reg_x + blit_dx;
    wire [10:0] rect_py = reg_y + blit_dy;
    wire        rect_in = (rect_px < reg_mode_w) && (rect_py < reg_mode_h);
    wire [9:0] font_addr = {blit_glyph, blit_dy[2:0]};
    wire [7:0] font_row  = (font_addr < 10'd768) ? font_rom[font_addr] : 8'd0;
    wire       font_bit  = font_row[3'd7 - blit_dx[2:0]];

    always_comb begin
        vram_a_we    = 1'b0;
        vram_a_addr  = cpu_vram_addr;
        vram_a_wdata = wdata_px;
        if (blit_st == BLIT_CLEAR) begin
            vram_a_we    = 1'b1;
            vram_a_addr  = blit_idx;
            vram_a_wdata = blit_col;
        end else if (blit_st == BLIT_RECT) begin
            vram_a_we    = rect_in;
            vram_a_addr  = {rect_py[7:0], rect_px[7:0]};
            vram_a_wdata = blit_col;
        end else if (blit_st == BLIT_CHAR) begin
            vram_a_we    = rect_in && (font_bit || !reg_bg[24]);
            vram_a_addr  = {rect_py[7:0], rect_px[7:0]};
            vram_a_wdata = font_bit ? blit_col : blit_bg;
        end else if (req && we && is_vram) begin
            vram_a_we    = 1'b1;
            vram_a_addr  = cpu_vram_addr;
            vram_a_wdata = wdata_px;
        end
    end

    // Synchronous Port A BRAM access
    always_ff @(posedge clk) begin
        if (vram_a_we) vram[vram_a_addr] <= vram_a_wdata;
        vram_a_q <= vram[vram_a_addr];
    end

    // Register & Blitter state machine
    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            frame_count   <= 32'd0;
            reg_x         <= 11'd0;
            reg_y         <= 11'd0;
            reg_w         <= 11'd0;
            reg_h         <= 11'd0;
            reg_mode_w    <= 11'(FB_W_PX);
            reg_mode_h    <= 11'(FB_H_PX);
            reg_color     <= 24'hFFFFFF;
            reg_bg        <= 25'h100_0000;
            reg_char      <= 8'd0;
            blit_st       <= BLIT_IDLE;
            blit_idx      <= 16'd0;
            blit_dx       <= 11'd0;
            blit_dy       <= 11'd0;
            blit_col      <= '0;
            blit_bg       <= '0;
            blit_glyph    <= 7'd0;
            vram_rd_valid <= 1'b0;
            vram_rd_addr_q <= 16'd0;
        end else begin
            vram_rd_valid <= (blit_st == BLIT_IDLE) && req && !we && is_vram;
            vram_rd_addr_q <= cpu_vram_addr;

            if (blit_st == BLIT_CLEAR) begin
                if (blit_idx == 16'(FB_PIXELS - 1)) blit_st <= BLIT_IDLE;
                else blit_idx <= blit_idx + 16'd1;
            end else if (blit_st == BLIT_RECT) begin
                if (blit_dx + 11'd1 >= reg_w) begin
                    blit_dx <= 11'd0;
                    if (blit_dy + 11'd1 >= reg_h) blit_st <= BLIT_IDLE;
                    else blit_dy <= blit_dy + 11'd1;
                end else begin
                    blit_dx <= blit_dx + 11'd1;
                end
            end else if (blit_st == BLIT_CHAR) begin
                if (blit_dx == 11'd7) begin
                    blit_dx <= 11'd0;
                    if (blit_dy == 11'd7) begin
                        blit_st <= BLIT_IDLE;
                        reg_x   <= reg_x + 11'd8;
                    end else begin
                        blit_dy <= blit_dy + 11'd1;
                    end
                end else begin
                    blit_dx <= blit_dx + 11'd1;
                end
            end else if (req && we && !is_vram) begin
                case (offset[3:0])
                    4'h2: begin
                        if (wdata[2:0] == 3'd1) begin
                            frame_count <= frame_count + 32'd1;
                        end else if (wdata[2:0] == 3'd2) begin
                            blit_st  <= BLIT_CLEAR;
                            blit_idx <= 16'd0;
                            blit_col <= fg_px;
                        end else if (wdata[2:0] == 3'd3 && reg_w != 11'd0 && reg_h != 11'd0) begin
                            blit_st  <= BLIT_RECT;
                            blit_dx  <= 11'd0;
                            blit_dy  <= 11'd0;
                            blit_col <= fg_px;
                        end else if (wdata[2:0] == 3'd4) begin
                            blit_st    <= BLIT_CHAR;
                            blit_dx    <= 11'd0;
                            blit_dy    <= 11'd0;
                            blit_col   <= fg_px;
                            blit_bg    <= bg_px;
                            blit_glyph <= (reg_char >= 8'h20 && reg_char <= 8'h7F)
                                          ? (reg_char[6:0] - 7'h20) : 7'd0;
                        end else if (wdata[2:0] == 3'd5) begin
                            reg_mode_w <= (reg_w > 11'(FB_W_PX)) ? 11'(FB_W_PX) : ((reg_w < 11'd160) ? 11'd160 : reg_w);
                            reg_mode_h <= (reg_h > 11'(FB_H_PX)) ? 11'(FB_H_PX) : ((reg_h < 11'd120) ? 11'd120 : reg_h);
                        end
                    end
                    4'h4: reg_x     <= wdata[10:0];
                    4'h5: reg_y     <= wdata[10:0];
                    4'h6: reg_w     <= wdata[10:0];
                    4'h7: reg_h     <= wdata[10:0];
                    4'h8: reg_color <= wdata[23:0];
                    4'h9: reg_bg    <= wdata[24:0];
                    4'hA: reg_char  <= wdata[7:0];
                    default: ;
                endcase
            end
        end
    end

    // Bus read/ready response
    always_comb begin
        ready = (blit_st == BLIT_IDLE);
        rdata = '0;
        if (is_vram) begin
            ready = (blit_st == BLIT_IDLE) && (we || (vram_rd_valid && vram_rd_addr_q == cpu_vram_addr));
            rdata = {{(XLEN-24){1'b0}}, unpack_rgb24(24'(vram_a_q))};
        end else begin
            case (offset[3:0])
                4'h0: rdata = {{(XLEN-11){1'b0}}, reg_mode_w};
                4'h1: rdata = {{(XLEN-11){1'b0}}, reg_mode_h};
                4'h3: rdata = {{(XLEN-32){1'b0}}, frame_count};
                4'h4: rdata = {{(XLEN-11){1'b0}}, reg_x};
                4'h5: rdata = {{(XLEN-11){1'b0}}, reg_y};
                4'h6: rdata = {{(XLEN-11){1'b0}}, reg_w};
                4'h7: rdata = {{(XLEN-11){1'b0}}, reg_h};
                4'h8: rdata = {{(XLEN-24){1'b0}}, reg_color};
                4'h9: rdata = {{(XLEN-25){1'b0}}, reg_bg};
                4'hA: rdata = {{(XLEN-8){1'b0}},  reg_char};
                4'hB: rdata = XLEN'(FB_W_PX);
                4'hC: rdata = XLEN'(FB_H_PX);
                default: rdata = '0;
            endcase
        end
    end

    // ------------------------------------------------------------------------
    // Port B: 640x480 @ 60 Hz VGA / DVI Timing & 2x Centered Integer Scaler
    // Active window: x in [64..575] (512px = 2x256), y in [48..431] (384px = 2x192)
    // ------------------------------------------------------------------------
    logic [9:0]            hcnt, vcnt;
    logic [COLOR_BITS-1:0] vram_b_q;
    logic                  in_fb_q;

    /* verilator lint_off UNUSEDSIGNAL */
    wire [9:0] fb_x_off = hcnt - 10'd64;
    wire [9:0] fb_y_off = vcnt - 10'd48;
    /* verilator lint_on UNUSEDSIGNAL */
    wire       in_fb    = (hcnt >= 10'd64) && (hcnt < 10'd576) &&
                          (vcnt >= 10'd48) && (vcnt < 10'd432);
    wire [15:0] scan_addr = {fb_y_off[8:1], fb_x_off[8:1]};

    always_ff @(posedge pix_clk or negedge rst_n) begin
        if (!rst_n) begin
            hcnt      <= 10'd0;
            vcnt      <= 10'd0;
            vid_hsync <= 1'b1;
            vid_vsync <= 1'b1;
            vid_de    <= 1'b0;
            in_fb_q   <= 1'b0;
        end else begin
            if (hcnt == 10'd799) begin
                hcnt <= 10'd0;
                if (vcnt == 10'd524) vcnt <= 10'd0;
                else                 vcnt <= vcnt + 10'd1;
            end else begin
                hcnt <= hcnt + 10'd1;
            end
            vid_hsync <= !((hcnt >= 10'd656) && (hcnt < 10'd752));
            vid_vsync <= !((vcnt >= 10'd490) && (vcnt < 10'd492));
            vid_de    <= (hcnt < 10'd640) && (vcnt < 10'd480);
            in_fb_q   <= in_fb;
        end
    end

    always_ff @(posedge pix_clk) begin
        vram_b_q <= vram[scan_addr];
    end

    wire [23:0] scan_rgb = in_fb_q ? unpack_rgb24(24'(vram_b_q)) : 24'h000000;
    assign vid_r = vid_de ? scan_rgb[23:16] : 8'd0;
    assign vid_g = vid_de ? scan_rgb[15:8]  : 8'd0;
    assign vid_b = vid_de ? scan_rgb[7:0]   : 8'd0;
endmodule
