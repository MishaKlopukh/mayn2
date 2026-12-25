// Synthesizable MAYN MicroSD SPI Storage Controller Tile (Tile 0x400)
// Register map:
//   0x00: SD_STATUS (R)   - bit0=busy, bit1=cs_active
//   0x01: SD_CS     (R/W) - bit0=1 asserts CS_N low (select card)
//   0x02: SD_CLKDIV (R/W) - 8-bit SPI clock divider (default 250 -> ~200 kHz init)
//   0x03: SD_XFER   (R/W) - Write byte to start 8-bit SPI transfer; Read stalls until done & returns RX byte
//   0x0100..0x01FF: 512-byte (128 x 32-bit) hardware sector staging buffer

module mayn_spi_sd #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,

    // MAYN Tile Bus Interface (Tile 0x400)
    input  logic            req,
    input  logic            we,
    input  logic [9:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready,

    // Physical SPI MicroSD Pins
    output logic            sd_sclk,
    output logic            sd_mosi,
    input  logic            sd_miso,
    output logic            sd_cs_n
);
    /* verilator lint_off UNUSEDSIGNAL */
    wire _unused_wdata = &{1'b0, wdata};
    /* verilator lint_on UNUSEDSIGNAL */

    // 512-byte sector buffer (128 x 32-bit words -> 1 BRAM / LUTRAM)
    logic [31:0] sec_buf [0:127];
    logic [31:0] buf_q;
    wire is_buf = (offset >= 10'h100) && (offset < 10'h180);
    wire [6:0] buf_addr = offset[6:0];

    always_ff @(posedge clk) begin
        if (req && we && is_buf) sec_buf[buf_addr] <= wdata[31:0];
        buf_q <= sec_buf[buf_addr];
    end

    // SPI Master FSM (Mode 0: CPOL=0, CPHA=0)
    logic       cs_active;
    logic [7:0] clkdiv;
    logic [7:0] div_cnt;
    logic       busy;
    logic [3:0] bit_cnt;
    logic [7:0] tx_sh, rx_sh;
    logic       sclk_r;
    logic       buf_rd_v;

    assign sd_cs_n = !cs_active;
    assign sd_sclk = sclk_r;
    assign sd_mosi = busy ? tx_sh[7] : 1'b1;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            cs_active <= 1'b0;
            clkdiv    <= 8'd250;
            div_cnt   <= 8'd0;
            busy      <= 1'b0;
            bit_cnt   <= 4'd0;
            tx_sh     <= 8'hFF;
            rx_sh     <= 8'hFF;
            sclk_r    <= 1'b0;
            buf_rd_v  <= 1'b0;
        end else begin
            buf_rd_v <= req && !we && is_buf;

            if (busy) begin
                if (div_cnt == 8'd0) begin
                    div_cnt <= clkdiv;
                    if (!sclk_r) begin
                        // Rising edge: sample MISO
                        sclk_r <= 1'b1;
                        rx_sh  <= {rx_sh[6:0], sd_miso};
                    end else begin
                        // Falling edge: shift MOSI
                        sclk_r <= 1'b0;
                        tx_sh  <= {tx_sh[6:0], 1'b1};
                        if (bit_cnt == 4'd7) begin
                            busy <= 1'b0;
                        end else begin
                            bit_cnt <= bit_cnt + 4'd1;
                        end
                    end
                end else begin
                    div_cnt <= div_cnt - 8'd1;
                end
            end else if (req && we && !is_buf) begin
                case (offset[2:0])
                    3'd1: cs_active <= wdata[0];
                    3'd2: clkdiv    <= wdata[7:0];
                    3'd3: begin
                        tx_sh   <= wdata[7:0];
                        busy    <= 1'b1;
                        bit_cnt <= 4'd0;
                        div_cnt <= clkdiv;
                        sclk_r  <= 1'b0;
                    end
                    default: ;
                endcase
            end
        end
    end

    always_comb begin
        ready = 1'b1;
        rdata = '0;
        if (is_buf) begin
            ready = we || buf_rd_v;
            rdata = {{(XLEN-32){1'b0}}, buf_q};
        end else begin
            case (offset[2:0])
                3'd0: rdata = {{(XLEN-2){1'b0}}, cs_active, busy};
                3'd1: rdata = {{(XLEN-1){1'b0}}, cs_active};
                3'd2: rdata = {{(XLEN-8){1'b0}}, clkdiv};
                3'd3: begin
                    ready = !busy;
                    rdata = {{(XLEN-8){1'b0}}, rx_sh};
                end
                default: rdata = '0;
            endcase
        end
    end
endmodule
