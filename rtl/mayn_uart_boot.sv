// Synthesizable Hardware UART Bootloader for MAYN FPGA Builds
// Streams a binary program over UART RX straight into Core 0's LRAM while
// holding soc_rst_n low, then releases reset so MAYN boots immediately!
//
// Wire protocol (sent from host over USB-UART):
//   Byte 0: 0x4D ('M')
//   Byte 1: 0x59 ('Y')
//   Byte 2: core_id (0..15)
//   Byte 3: n_words[7:0]
//   Byte 4: n_words[15:8]
//   Bytes 5..: n_words little-endian XLEN-bit words (4 bytes for 32b, 8 bytes for 64b)
//
// While idle, UART RX bytes pass straight through to the running MAYN SoC!
// Sending "MY" triggers a clean reset + reload at any time (or hold boot_btn).

module mayn_uart_boot #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,

    // Incoming UART RX byte stream (from mayn_uart)
    input  logic            rx_valid,
    input  logic [7:0]      rx_data,
    output logic            rx_ack_boot,

    // Boot trigger (optional button/switch, or 1 to allow magic-header trigger)
    input  logic            boot_enable,

    // Output to mayn_mp_soc reset & loader port
    output logic            boot_active,
    output logic            load_we,
    output logic [3:0]      load_core,
    output logic [15:0]     load_addr,
    output logic [XLEN-1:0] load_wdata
);
    localparam int BYTES_PER_WORD = XLEN / 8;

    typedef enum logic [2:0] {
        B_IDLE  = 3'd0,
        B_MAG2  = 3'd1,
        B_CORE  = 3'd2,
        B_LEN0  = 3'd3,
        B_LEN1  = 3'd4,
        B_DATA  = 3'd5
    } bstate_t;

    bstate_t         st;
    logic [15:0]     words_left;
    logic [15:0]     addr_r;
    logic [3:0]      core_r;
    logic [2:0]      byte_idx;
    logic [XLEN-1:0] word_buf;

    assign boot_active = (st != B_IDLE) && (st != B_MAG2);
    assign rx_ack_boot = boot_enable && rx_valid && (st != B_IDLE || rx_data == 8'h4D);
    assign load_core   = core_r;
    assign load_addr   = addr_r;
    assign load_wdata  = word_buf;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            st         <= B_IDLE;
            words_left <= 16'd0;
            addr_r     <= 16'd0;
            core_r     <= 4'd0;
            byte_idx   <= 3'd0;
            word_buf   <= '0;
            load_we    <= 1'b0;
        end else begin
            load_we <= 1'b0;

            if (!boot_enable) begin
                st <= B_IDLE;
            end else if (rx_valid) begin
                case (st)
                    B_IDLE: begin
                        if (rx_data == 8'h4D) st <= B_MAG2; // 'M'
                    end
                    B_MAG2: begin
                        if (rx_data == 8'h59) st <= B_CORE; // 'Y'
                        else                  st <= B_IDLE;
                    end
                    B_CORE: begin
                        core_r <= rx_data[3:0];
                        st     <= B_LEN0;
                    end
                    B_LEN0: begin
                        words_left[7:0] <= rx_data;
                        st              <= B_LEN1;
                    end
                    B_LEN1: begin
                        words_left[15:8] <= rx_data;
                        addr_r           <= 16'd0;
                        byte_idx         <= 3'd0;
                        if ({rx_data, words_left[7:0]} == 16'd0) st <= B_IDLE;
                        else                                     st <= B_DATA;
                    end
                    B_DATA: begin
                        word_buf[byte_idx * 8 +: 8] <= rx_data;
                        if (int'(byte_idx) + 1 >= BYTES_PER_WORD) begin
                            byte_idx <= 3'd0;
                            load_we  <= 1'b1;
                            if (words_left <= 16'd1) begin
                                st <= B_IDLE;
                            end else begin
                                words_left <= words_left - 16'd1;
                            end
                        end else begin
                            byte_idx <= byte_idx + 3'd1;
                        end
                    end
                    default: st <= B_IDLE;
                endcase
            end

            // Increment address on the cycle after load_we pulses
            if (load_we) addr_r <= addr_r + 16'd1;
        end
    end
endmodule
