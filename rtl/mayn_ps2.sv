// Synthesizable MAYN PS/2 HID Input Controller Tile (Tile 0x900)
// Register-compatible with emu/mod_input.c:
//   0x00: IN_COUNT     (R) - Number of queued events in FIFO
//   0x01: IN_POP       (R) - Non-blocking pop (0 if empty)
//   0x02: IN_WAIT      (R) - Blocking pop (stalls via ready=0 if empty)
//   0x03: IN_MOUSE_X   (R) - Live mouse X
//   0x04: IN_MOUSE_Y   (R) - Live mouse Y
//   0x05: IN_MOUSE_BTN (R) - Live mouse button bitmask
//   0x06: IN_INJECT    (W) - Software/testbench event injection (32-bit packed event)
//
// Packed 32-bit event format: {type[7:0], data[23:0]}
//   type 1 = EV_KEY_DOWN, type 2 = EV_KEY_UP, data[7:0] = ASCII or raw scancode

module mayn_ps2 #(
    parameter int XLEN  = 32,
    parameter int DEPTH = 64
) (
    input  logic            clk,
    input  logic            rst_n,

    // MAYN Tile Bus Interface (Tile 0x900)
    input  logic            req,
    input  logic            we,
    input  logic [2:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready,

    // Physical PS/2 pins (works directly with Basys 3 / Nexys USB-HID or ULX3S US2)
    input  logic            ps2_clk,
    input  logic            ps2_data
);
    localparam int AW = $clog2(DEPTH);
    /* verilator lint_off UNUSEDSIGNAL */
    wire _unused_wdata = &{1'b0, wdata};
    /* verilator lint_on UNUSEDSIGNAL */

    // Synchronize PS/2 clock & data + falling edge detect
    logic [2:0] pclk_sync;
    logic [1:0] pdat_sync;
    wire pclk_fall = (pclk_sync[2:1] == 2'b10);

    // 11-bit PS/2 frame receiver (start=0, 8 data LSB-first, odd parity, stop=1)
    logic [3:0]  rx_bit;
    /* verilator lint_off UNUSEDSIGNAL */
    logic [10:0] rx_shift;
    /* verilator lint_on UNUSEDSIGNAL */
    logic        rx_valid;
    logic [7:0]  rx_byte;
    logic        key_release;

    // Minimal Set-2 scancode -> ASCII lookup (printable + Enter/BS/Esc/Space)
    function automatic logic [7:0] scancode_to_ascii(input logic [7:0] sc);
        case (sc)
            8'h1C: scancode_to_ascii = 8'h61; // a
            8'h32: scancode_to_ascii = 8'h62; // b
            8'h21: scancode_to_ascii = 8'h63; // c
            8'h23: scancode_to_ascii = 8'h64; // d
            8'h24: scancode_to_ascii = 8'h65; // e
            8'h2B: scancode_to_ascii = 8'h66; // f
            8'h34: scancode_to_ascii = 8'h67; // g
            8'h33: scancode_to_ascii = 8'h68; // h
            8'h43: scancode_to_ascii = 8'h69; // i
            8'h3B: scancode_to_ascii = 8'h6A; // j
            8'h42: scancode_to_ascii = 8'h6B; // k
            8'h4B: scancode_to_ascii = 8'h6C; // l
            8'h3A: scancode_to_ascii = 8'h6D; // m
            8'h31: scancode_to_ascii = 8'h6E; // n
            8'h44: scancode_to_ascii = 8'h6F; // o
            8'h4D: scancode_to_ascii = 8'h70; // p
            8'h15: scancode_to_ascii = 8'h71; // q
            8'h2D: scancode_to_ascii = 8'h72; // r
            8'h1B: scancode_to_ascii = 8'h73; // s
            8'h2C: scancode_to_ascii = 8'h74; // t
            8'h3C: scancode_to_ascii = 8'h75; // u
            8'h2A: scancode_to_ascii = 8'h76; // v
            8'h1D: scancode_to_ascii = 8'h77; // w
            8'h22: scancode_to_ascii = 8'h78; // x
            8'h35: scancode_to_ascii = 8'h79; // y
            8'h1A: scancode_to_ascii = 8'h7A; // z
            8'h45: scancode_to_ascii = 8'h30; // 0
            8'h16: scancode_to_ascii = 8'h31; // 1
            8'h1E: scancode_to_ascii = 8'h32; // 2
            8'h26: scancode_to_ascii = 8'h33; // 3
            8'h25: scancode_to_ascii = 8'h34; // 4
            8'h2E: scancode_to_ascii = 8'h35; // 5
            8'h36: scancode_to_ascii = 8'h36; // 6
            8'h3D: scancode_to_ascii = 8'h37; // 7
            8'h3E: scancode_to_ascii = 8'h38; // 8
            8'h46: scancode_to_ascii = 8'h39; // 9
            8'h29: scancode_to_ascii = 8'h20; // space
            8'h5A: scancode_to_ascii = 8'h0A; // enter
            8'h66: scancode_to_ascii = 8'h08; // backspace
            8'h76: scancode_to_ascii = 8'h1B; // esc
            default: scancode_to_ascii = sc;
        endcase
    endfunction

    // Synchronous FIFO (BRAM/SLICEM friendly FWFT)
    logic [31:0] mem [0:DEPTH-1];
    logic [AW-1:0] head, tail;
    logic [AW:0]   count;
    logic [31:0]   head_q;

    wire full  = (count == (AW+1)'(DEPTH));
    wire empty = (count == '0);

    wire sw_push  = req && we && (offset == 3'd6) && !full;
    wire ps2_push = rx_valid && (rx_byte != 8'hF0) && (rx_byte != 8'hE0) && !full;
    wire do_push  = sw_push || ps2_push;
    wire [31:0] push_ev = sw_push ? wdata[31:0]
                                  : {(key_release ? 8'd2 : 8'd1), 16'd0, scancode_to_ascii(rx_byte)};

    wire do_pop = req && !we && ((offset == 3'd1 && !empty) || (offset == 3'd2 && !empty));

    wire [AW-1:0] next_head = do_pop ? (head + 1'b1) : head;

    always_ff @(posedge clk) begin
        if (do_push) mem[tail] <= push_ev;
        head_q <= mem[next_head];
    end

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            pclk_sync   <= 3'b111;
            pdat_sync   <= 2'b11;
            rx_bit      <= 4'd0;
            rx_shift    <= 11'd0;
            rx_valid    <= 1'b0;
            rx_byte     <= 8'd0;
            key_release <= 1'b0;
            head        <= '0;
            tail        <= '0;
            count       <= '0;
        end else begin
            pclk_sync <= {pclk_sync[1:0], ps2_clk};
            pdat_sync <= {pdat_sync[0],   ps2_data};
            rx_valid  <= 1'b0;

            if (pclk_fall) begin
                rx_shift <= {pdat_sync[1], rx_shift[10:1]};
                if (rx_bit == 4'd10) begin
                    rx_bit <= 4'd0;
                    // Validate start=0, stop=1, odd parity
                    if (!rx_shift[1] && pdat_sync[1] && (^rx_shift[10:2])) begin
                        rx_byte  <= rx_shift[9:2];
                        rx_valid <= 1'b1;
                    end
                end else begin
                    rx_bit <= rx_bit + 4'd1;
                end
            end

            if (rx_valid) begin
                if (rx_byte == 8'hF0)      key_release <= 1'b1;
                else if (rx_byte != 8'hE0) key_release <= 1'b0;
            end

            if (do_push) tail <= tail + 1'b1;
            if (do_pop)  head <= head + 1'b1;
            case ({do_push, do_pop})
                2'b10: count <= count + 1'b1;
                2'b01: count <= count - 1'b1;
                default: ;
            endcase
        end
    end

    always_comb begin
        ready = 1'b1;
        rdata = '0;
        case (offset)
            3'd0: rdata = {{(XLEN-AW-1){1'b0}}, count};
            3'd1: rdata = empty ? '0 : {{(XLEN-32){1'b0}}, head_q};
            3'd2: begin
                ready = !empty;
                rdata = empty ? '0 : {{(XLEN-32){1'b0}}, head_q};
            end
            3'd3, 3'd4, 3'd5: rdata = '0; // mouse X/Y/btn (0 on keyboard-only PS/2)
            default: rdata = '0;
        endcase
    end
endmodule
