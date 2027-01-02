// Synthesizable MAYN SPI Storage Controller Tile (Tile 0x400)
// Register map:
//   0x00: SPI_STATUS (R)   - bit0=busy, bit1=cs_active (any CS asserted)
//   0x01: SPI_CTRL   (R/W) - bits[2:1]={CPOL,CPHA}, bits[N_CS+2:3]=cs_n (active-low), bit0=reserved
//   0x02: SPI_DIV    (R/W) - 8-bit SPI clock divider (default 250)
//   0x03: SPI_TXRX   (R/W) - Write byte to start 8-bit transfer; Read/Write stalls while busy
//   0x04: SPI_BURST  (W)   - Write 1=TX 512B from sec_buf, 2=RX 512B into sec_buf (stalls while busy)
//   0x0100..(0x0100 + BUF_WORDS - 1): 512-byte hardware sector staging buffer (XLEN-wide words)

module mayn_spi_sd #(
    parameter int XLEN = 32,
    parameter int N_CS = 4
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

    // Physical SPI Pins
    output logic            sd_sclk,
    output logic            sd_mosi,
    input  logic            sd_miso,
    output logic [N_CS-1:0] sd_cs_n
);
    localparam int BYTES_PER_WORD = XLEN / 8;
    localparam int BUF_WORDS      = 512 / BYTES_PER_WORD; // 128 (32b) or 64 (64b)
    localparam int BUF_ADDR_BITS  = $clog2(BUF_WORDS);    // 7 (32b) or 6 (64b)
    localparam int LANE_BITS      = $clog2(BYTES_PER_WORD);

    // 512-byte sector buffer (XLEN-wide words for direct DMA copy)
    logic [XLEN-1:0] sec_buf [0:BUF_WORDS-1];
    logic [XLEN-1:0] buf_q;
    wire is_buf = (offset >= 10'h100) && (offset < (10'h100 + BUF_WORDS));
    wire [BUF_ADDR_BITS-1:0] buf_addr = offset[BUF_ADDR_BITS-1:0];

    // 2-FF synchronizer for external MISO pin
    logic [1:0] miso_sync;
    wire miso_s = miso_sync[1];

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) miso_sync <= 2'b11;
        else        miso_sync <= {miso_sync[0], sd_miso};
    end

    // SPI Master state
    logic [N_CS-1:0] cs_n_r;
    logic            cpol, cpha;
    logic [7:0]      clkdiv;
    logic [7:0]      div_cnt;
    logic            busy;
    logic [1:0]      burst_mode; // 0=single byte, 1=TX 512B, 2=RX 512B
    logic [8:0]      byte_idx;
    logic [3:0]      bit_cnt;
    logic [7:0]      tx_sh, rx_sh;
    logic [XLEN-1:0] rx_word;
    logic            sclk_r;
    logic            buf_rd_v;

    // FSM-to-BRAM control
    logic                    fsm_buf_we;
    logic [BUF_ADDR_BITS-1:0] fsm_buf_addr;
    logic [XLEN-1:0]         fsm_buf_wdata;

    wire [BUF_ADDR_BITS-1:0] bram_addr = (busy && burst_mode != 2'd0) ? fsm_buf_addr : buf_addr;

    always_ff @(posedge clk) begin
        if (fsm_buf_we) begin
            sec_buf[fsm_buf_addr] <= fsm_buf_wdata;
        end else if (req && we && is_buf && !busy) begin
            sec_buf[buf_addr] <= wdata;
        end
        buf_q <= sec_buf[bram_addr];
    end

    // MSB-first byte extraction from current XLEN word
    wire [LANE_BITS-1:0] tx_lane = byte_idx[LANE_BITS-1:0];
    wire [7:0] tx_buf_byte = sec_buf[byte_idx[8:LANE_BITS]][((BYTES_PER_WORD - 1 - int'(tx_lane)) * 8) +: 8];

    assign sd_cs_n = cs_n_r;
    assign sd_sclk = sclk_r ^ cpol;
    assign sd_mosi = busy ? tx_sh[7] : 1'b1;

    wire is_reg = (offset < 10'h005);

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            cs_n_r     <= {N_CS{1'b1}};
            cpol       <= 1'b0;
            cpha       <= 1'b0;
            clkdiv     <= 8'd250;
            div_cnt    <= 8'd0;
            busy       <= 1'b0;
            burst_mode <= 2'd0;
            byte_idx   <= 9'd0;
            bit_cnt    <= 4'd0;
            tx_sh      <= 8'hFF;
            rx_sh      <= 8'hFF;
            rx_word    <= '0;
            sclk_r     <= 1'b0;
            buf_rd_v   <= 1'b0;
            fsm_buf_we <= 1'b0;
        end else begin
            buf_rd_v   <= req && !we && is_buf;
            fsm_buf_we <= 1'b0;

            if (busy) begin
                if (div_cnt == 8'd0) begin
                    div_cnt <= clkdiv;
                    if (!sclk_r) begin
                        // Leading edge
                        sclk_r <= 1'b1;
                        if (!cpha) rx_sh <= {rx_sh[6:0], miso_s};
                    end else begin
                        // Trailing edge
                        sclk_r <= 1'b0;
                        if (cpha) rx_sh <= {rx_sh[6:0], miso_s};
                        tx_sh <= {tx_sh[6:0], 1'b1};

                        if (bit_cnt == 4'd7) begin
                            bit_cnt <= 4'd0;
                            if (burst_mode == 2'd0) begin
                                busy <= 1'b0;
                            end else begin
                                // RX burst: pack completed byte into rx_word and commit on last byte of word
                                if (burst_mode == 2'd2) begin
                                    logic [7:0] done_byte;
                                    logic [XLEN-1:0] next_word;
                                    done_byte = cpha ? {rx_sh[6:0], miso_s} : rx_sh;
                                    next_word = {rx_word[XLEN-9:0], done_byte};
                                    rx_word   <= next_word;
                                    if (byte_idx[LANE_BITS-1:0] == {LANE_BITS{1'b1}}) begin
                                        fsm_buf_we    <= 1'b1;
                                        fsm_buf_addr  <= byte_idx[8:LANE_BITS];
                                        fsm_buf_wdata <= next_word;
                                    end
                                end

                                if (byte_idx == 9'd511) begin
                                    busy       <= 1'b0;
                                    burst_mode <= 2'd0;
                                end else begin
                                    byte_idx <= byte_idx + 9'd1;
                                    tx_sh    <= (burst_mode == 2'd1) ?
                                                sec_buf[(byte_idx + 9'd1) >> LANE_BITS][((BYTES_PER_WORD - 1 - int'((byte_idx + 9'd1) & (BYTES_PER_WORD - 1))) * 8) +: 8] :
                                                8'hFF;
                                end
                            end
                        end else begin
                            bit_cnt <= bit_cnt + 4'd1;
                        end
                    end
                end else begin
                    div_cnt <= div_cnt - 8'd1;
                end
            end else if (req && we && is_reg) begin
                case (offset[2:0])
                    3'd1: begin
                        cpha   <= wdata[1];
                        cpol   <= wdata[2];
                        cs_n_r <= wdata[N_CS+2:3];
                    end
                    3'd2: clkdiv <= wdata[7:0];
                    3'd3: begin
                        tx_sh      <= wdata[7:0];
                        burst_mode <= 2'd0;
                        busy       <= 1'b1;
                        bit_cnt    <= 4'd0;
                        div_cnt    <= clkdiv;
                        sclk_r     <= 1'b0;
                    end
                    3'd4: begin
                        if (wdata[1:0] == 2'd1 || wdata[1:0] == 2'd2) begin
                            burst_mode <= wdata[1:0];
                            byte_idx   <= 9'd0;
                            bit_cnt    <= 4'd0;
                            div_cnt    <= clkdiv;
                            sclk_r     <= 1'b0;
                            tx_sh      <= (wdata[1:0] == 2'd1) ? sec_buf[0][(XLEN-1) -: 8] : 8'hFF;
                            busy       <= 1'b1;
                        end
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
            ready = !busy && (we || buf_rd_v);
            rdata = buf_q;
        end else if (is_reg) begin
            case (offset[2:0])
                3'd0: rdata = {{(XLEN-2){1'b0}}, ~(&cs_n_r), busy};
                3'd1: rdata = {{(XLEN-(N_CS+3)){1'b0}}, cs_n_r, cpol, cpha, 1'b0};
                3'd2: rdata = {{(XLEN-8){1'b0}}, clkdiv};
                3'd3: begin
                    ready = !busy;
                    rdata = {{(XLEN-8){1'b0}}, rx_sh};
                end
                3'd4: ready = !busy;
                default: rdata = '0;
            endcase
        end
    end
endmodule