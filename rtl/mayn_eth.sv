// MAYN Ethernet MAC / Frame Buffer Tile (Tile 0xC00)
// Word-addressed register interface matching emu/mod_eth.c:
//   0x00       ETH_STATUS   (R)   bit0=LINK_UP, bit1=RX_READY, bit2=TX_READY, bit3=LOOPBACK, [15:8]=RX_COUNT
//   0x01       ETH_CTRL     (R/W) bit0=ENABLE(reset 1), bit1=PROMISC, bit2=LOOPBACK, bit3=IRQ_EN
//   0x02       ETH_CMD      (W)   1=TX_SEND, 2=RX_POP, 3=RX_FLUSH
//   0x03       ETH_TX_LEN   (R/W) bytes (14..1518)
//   0x04       ETH_RX_LEN   (R)   bytes (0 if empty)
//   0x05       ETH_MAC_LO   (R/W) mac[2..5], default 0x41594E01
//   0x06       ETH_MAC_HI   (R/W) mac[0..1], default 0x024D
//   0x07       ETH_TX_CNT   (R)
//   0x08       ETH_RX_CNT   (R)
//   0x09       ETH_DROP_CNT (R)
//   0x100..27F ETH_TX_BUF   (R/W) 384 x 32-bit words (1536 bytes, big-endian)
//   0x300..47F ETH_RX_BUF   (R)   384 x 32-bit words (1536 bytes, big-endian)

module mayn_eth #(
    parameter int XLEN      = 32,
    parameter int BUF_WORDS = 384
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [10:0]     offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready,

    // External byte-stream frame interface (PHY bridge on FPGA, host adapter in Verilator)
    output logic            ext_tx_valid,
    output logic [7:0]      ext_tx_data,
    output logic            ext_tx_last,
    input  logic            ext_tx_ready,
    input  logic            ext_rx_valid,
    input  logic [7:0]      ext_rx_data,
    input  logic            ext_rx_last,
    output logic            ext_rx_ready
);
    localparam logic [10:0] REG_STATUS   = 11'h000;
    localparam logic [10:0] REG_CTRL     = 11'h001;
    localparam logic [10:0] REG_CMD      = 11'h002;
    localparam logic [10:0] REG_TX_LEN   = 11'h003;
    localparam logic [10:0] REG_RX_LEN   = 11'h004;
    localparam logic [10:0] REG_MAC_LO   = 11'h005;
    localparam logic [10:0] REG_MAC_HI   = 11'h006;
    localparam logic [10:0] REG_TX_CNT   = 11'h007;
    localparam logic [10:0] REG_RX_CNT   = 11'h008;
    localparam logic [10:0] REG_DROP_CNT = 11'h009;

    localparam logic [10:0] TX_BUF_BASE  = 11'h100;
    localparam logic [10:0] TX_BUF_END   = 11'h280; // 0x100 + 384
    localparam logic [10:0] RX_BUF_BASE  = 11'h300;
    localparam logic [10:0] RX_BUF_END   = 11'h480; // 0x300 + 384

    logic [31:0] ctrl;
    logic [10:0] tx_len;
    logic [10:0] rx_len;
    logic        rx_ready;
    logic [31:0] mac_lo;
    logic [15:0] mac_hi;
    logic [31:0] tx_cnt;
    logic [31:0] rx_cnt;
    logic [31:0] drop_cnt;

    logic [31:0] tx_buf [0:BUF_WORDS-1];
    logic [31:0] rx_buf [0:BUF_WORDS-1];

    // Internal TX -> RX loopback copy FSM
    logic        copy_busy;
    logic [8:0]  copy_idx;
    logic [8:0]  copy_words;
    logic        tx_stream_busy;
    logic [10:0] tx_stream_pos;
    logic [10:0] rx_stream_pos;
    logic [23:0] rx_word_acc;

    wire [10:0] tx_buf_off = offset - TX_BUF_BASE;
    wire [10:0] rx_buf_off = offset - RX_BUF_BASE;
    wire        in_tx_buf  = (offset >= TX_BUF_BASE) && (offset < TX_BUF_END);
    wire        in_rx_buf  = (offset >= RX_BUF_BASE) && (offset < RX_BUF_END);
    wire [31:0] wdata32    = wdata[31:0];

    wire [31:0] status_word = {
        16'h0000,
        rx_ready ? 8'd1 : 8'd0,
        4'b0000,
        ctrl[2],      // bit 3: LOOPBACK
        ~(copy_busy | tx_stream_busy), // bit 2: TX_READY
        rx_ready,     // bit 1: RX_READY
        ctrl[0]       // bit 0: LINK_UP (enabled)
    };

    wire [10:0] tx_len_clamped = (wdata[10:0] > 11'd1536) ? 11'd1536 : wdata[10:0];
    wire [10:0] tx_words_calc  = (tx_len + 11'd3) >> 2;

    // Big-endian byte extraction from tx_buf for external streaming
    wire [31:0] tx_cur_word = tx_buf[tx_stream_pos[10:2]];
    wire [7:0]  tx_cur_byte = (tx_stream_pos[1:0] == 2'd0) ? tx_cur_word[31:24] :
                              (tx_stream_pos[1:0] == 2'd1) ? tx_cur_word[23:16] :
                              (tx_stream_pos[1:0] == 2'd2) ? tx_cur_word[15:8]  :
                                                             tx_cur_word[7:0];

    assign ext_tx_valid = tx_stream_busy;
    assign ext_tx_data  = tx_cur_byte;
    assign ext_tx_last  = tx_stream_busy && (tx_stream_pos + 11'd1 >= tx_len);
    assign ext_rx_ready = !rx_ready && !copy_busy && ctrl[0] && !ctrl[2];

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            ctrl           <= 32'h0000_0001; // ENABLE=1
            tx_len         <= 11'd0;
            rx_len         <= 11'd0;
            rx_ready       <= 1'b0;
            mac_lo         <= 32'h4159_4E01;
            mac_hi         <= 16'h024D;
            tx_cnt         <= 32'd0;
            rx_cnt         <= 32'd0;
            drop_cnt       <= 32'd0;
            copy_busy      <= 1'b0;
            copy_idx       <= 9'd0;
            copy_words     <= 9'd0;
            tx_stream_busy <= 1'b0;
            tx_stream_pos  <= 11'd0;
            rx_stream_pos  <= 11'd0;
            rx_word_acc    <= 24'd0;
        end else begin
            // External RX byte stream -> rx_buf
            if (ext_rx_valid && ext_rx_ready) begin
                case (rx_stream_pos[1:0])
                    2'd0: rx_word_acc[23:16] <= ext_rx_data;
                    2'd1: rx_word_acc[15:8]  <= ext_rx_data;
                    2'd2: rx_word_acc[7:0]   <= ext_rx_data;
                    2'd3: begin
                        rx_buf[rx_stream_pos[10:2]] <= {rx_word_acc[23:0], ext_rx_data};
                    end
                endcase
                if (ext_rx_last || rx_stream_pos == 11'd1535) begin
                    if (rx_stream_pos[1:0] != 2'd3) begin
                        rx_buf[rx_stream_pos[10:2]] <= {
                            (rx_stream_pos[1:0] == 2'd0) ? ext_rx_data : rx_word_acc[23:16],
                            (rx_stream_pos[1:0] == 2'd1) ? ext_rx_data : (rx_stream_pos[1:0] > 2'd1 ? rx_word_acc[15:8] : 8'd0),
                            (rx_stream_pos[1:0] == 2'd2) ? ext_rx_data : 8'd0,
                            8'd0
                        };
                    end
                    rx_ready      <= 1'b1;
                    rx_len        <= rx_stream_pos + 11'd1;
                    rx_cnt        <= rx_cnt + 32'd1;
                    rx_stream_pos <= 11'd0;
                end else begin
                    rx_stream_pos <= rx_stream_pos + 11'd1;
                end
            end

            if (tx_stream_busy) begin
                if (ext_tx_ready) begin
                    if (tx_stream_pos + 11'd1 >= tx_len) begin
                        tx_stream_busy <= 1'b0;
                        tx_stream_pos  <= 11'd0;
                    end else begin
                        tx_stream_pos <= tx_stream_pos + 11'd1;
                    end
                end
            end else if (copy_busy) begin
                rx_buf[copy_idx] <= tx_buf[copy_idx];
                if (copy_idx + 9'd1 >= copy_words) begin
                    copy_busy <= 1'b0;
                    rx_ready  <= 1'b1;
                    rx_len    <= tx_len;
                    rx_cnt    <= rx_cnt + 32'd1;
                end else begin
                    copy_idx <= copy_idx + 9'd1;
                end
            end else if (req && we) begin
                if (in_tx_buf) begin
                    tx_buf[tx_buf_off[8:0]] <= wdata32;
                end else begin
                    case (offset)
                        REG_CTRL:   ctrl   <= {28'd0, wdata32[3:0]};
                        REG_TX_LEN: tx_len <= tx_len_clamped;
                        REG_MAC_LO: mac_lo <= wdata32;
                        REG_MAC_HI: mac_hi <= wdata32[15:0];
                        REG_CMD: begin
                            if (wdata32 == 32'd1) begin
                                // TX_SEND
                                if (ctrl[0] && (tx_len >= 11'd14) && (tx_len <= 11'd1536)) begin
                                    tx_cnt <= tx_cnt + 32'd1;
                                    if (ctrl[2]) begin
                                        // Loopback mode: copy tx_buf -> rx_buf
                                        if (!rx_ready) begin
                                            copy_busy  <= 1'b1;
                                            copy_idx   <= 9'd0;
                                            copy_words <= (tx_words_calc > 11'(BUF_WORDS)) ?
                                                          9'(BUF_WORDS) : tx_words_calc[8:0];
                                        end else begin
                                            drop_cnt <= drop_cnt + 32'd1;
                                        end
                                    end else begin
                                        tx_stream_busy <= 1'b1;
                                        tx_stream_pos  <= 11'd0;
                                    end
                                end else begin
                                    drop_cnt <= drop_cnt + 32'd1;
                                end
                            end else if (wdata32 == 32'd2) begin
                                // RX_POP
                                rx_ready <= 1'b0;
                                rx_len   <= 11'd0;
                            end else if (wdata32 == 32'd3) begin
                                // RX_FLUSH
                                rx_ready <= 1'b0;
                                rx_len   <= 11'd0;
                            end
                        end
                        default: ;
                    endcase
                end
            end
        end
    end

    logic [31:0] rdata32;
    always_comb begin
        rdata32 = 32'd0;
        if (in_tx_buf) begin
            rdata32 = tx_buf[tx_buf_off[8:0]];
        end else if (in_rx_buf) begin
            rdata32 = rx_ready ? rx_buf[rx_buf_off[8:0]] : 32'd0;
        end else begin
            case (offset)
                REG_STATUS:   rdata32 = status_word;
                REG_CTRL:     rdata32 = ctrl;
                REG_TX_LEN:   rdata32 = {21'd0, tx_len};
                REG_RX_LEN:   rdata32 = {21'd0, rx_len};
                REG_MAC_LO:   rdata32 = mac_lo;
                REG_MAC_HI:   rdata32 = {16'd0, mac_hi};
                REG_TX_CNT:   rdata32 = tx_cnt;
                REG_RX_CNT:   rdata32 = rx_cnt;
                REG_DROP_CNT: rdata32 = drop_cnt;
                default:      rdata32 = 32'd0;
            endcase
        end
    end

    assign rdata = XLEN'(rdata32);
    assign ready = 1'b1;

    // Suppress unused upper bits of wdata (on 64-bit builds) and buf offsets
    wire _unused_ok = &{1'b0, wdata, tx_buf_off[10:9], rx_buf_off[10:9]};
endmodule
