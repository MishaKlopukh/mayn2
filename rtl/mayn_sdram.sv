// Synthesizable 16-bit SDRAM Controller + Direct-Mapped BRAM Cache
// Targets ULX3S 32MB MT48LC16M16 (13-bit row, 9-bit col, 2-bit bank, 16-bit DQ).
// Exposes a simple stall-on-ready MAYN memory interface (32-bit or 64-bit words):
//   - Cache read hit:  1 cycle (BRAM)
//   - Cache miss/write: stalls ready=0 while SDRAM executes ACTIVE -> RD/WR -> PRECHARGE

module mayn_sdram #(
    parameter int XLEN        = 32,
    parameter int CACHE_WORDS = 1024, // 4 KB (XLEN=32) or 8 KB (XLEN=64)
    parameter int REFRESH_CYC = 750   // ~7.8 us @ 100 MHz
) (
    input  logic            clk,
    input  logic            rst_n,

    // MAYN Bus Interface (23-bit word address = 32 MB at XLEN=32, 64 MB at XLEN=64)
    input  logic            req,
    input  logic            we,
    input  logic [22:0]     addr,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready,

    // Physical 16-bit SDRAM Interface
    output logic            sdram_cke,
    output logic            sdram_cs_n,
    output logic            sdram_ras_n,
    output logic            sdram_cas_n,
    output logic            sdram_we_n,
    output logic [1:0]      sdram_ba,
    output logic [12:0]     sdram_a,
    output logic [1:0]      sdram_dqm,
    input  logic [15:0]     sdram_dq_in,
    output logic [15:0]     sdram_dq_out,
    output logic            sdram_dq_oe
);
    localparam int IDX_W  = $clog2(CACHE_WORDS);
    localparam int TAG_W  = 23 - IDX_W;
    localparam int BEATS  = XLEN / 16; // 2 beats (32b) or 4 beats (64b)

    // SDRAM command encodings {cs_n, ras_n, cas_n, we_n}
    localparam logic [3:0] CMD_NOP   = 4'b0111;
    localparam logic [3:0] CMD_ACT   = 4'b0011;
    localparam logic [3:0] CMD_READ  = 4'b0101;
    localparam logic [3:0] CMD_WRITE = 4'b0100;
    localparam logic [3:0] CMD_PRE   = 4'b0010;
    localparam logic [3:0] CMD_REF   = 4'b0001;
    localparam logic [3:0] CMD_LMR   = 4'b0000;

    // Direct-mapped BRAM cache (data + tag/valid)
    logic [XLEN-1:0] cache_data [0:CACHE_WORDS-1];
    logic [TAG_W:0]  cache_meta [0:CACHE_WORDS-1]; // {valid, tag}

    wire [IDX_W-1:0] req_idx = addr[IDX_W-1:0];
    wire [TAG_W-1:0] req_tag = addr[22:IDX_W];

    logic [XLEN-1:0] cache_q;
    logic [TAG_W:0]  meta_q;
    logic            lookup_v;
    logic [22:0]     lookup_addr;

    logic            fill_we;
    logic [IDX_W-1:0] fill_idx;
    logic [TAG_W-1:0] fill_tag;
    logic [XLEN-1:0] fill_data;

    always_ff @(posedge clk) begin
        if (fill_we) begin
            cache_data[fill_idx] <= fill_data;
            cache_meta[fill_idx] <= {1'b1, fill_tag};
        end
        cache_q <= cache_data[req_idx];
        meta_q  <= cache_meta[req_idx];
    end

    wire cache_hit = lookup_v && (lookup_addr == addr) &&
                     meta_q[TAG_W] && (meta_q[TAG_W-1:0] == req_tag);

    // SDRAM FSM
    typedef enum logic [3:0] {
        ST_INIT_WAIT = 4'd0,
        ST_INIT_PRE  = 4'd1,
        ST_INIT_REF1 = 4'd2,
        ST_INIT_REF2 = 4'd3,
        ST_INIT_LMR  = 4'd4,
        ST_IDLE      = 4'd5,
        ST_ACT       = 4'd6,
        ST_READ      = 4'd7,
        ST_READ_WAIT = 4'd8,
        ST_WRITE     = 4'd9,
        ST_PRE       = 4'd10,
        ST_REF       = 4'd11,
        ST_DONE      = 4'd12
    } state_t;

    state_t      st;
    logic [13:0] wait_cnt;
    logic [9:0]  ref_cnt;
    logic        ref_pend;
    logic [2:0]  beat;
    logic        lat_we;
    logic [22:0] lat_addr;
    logic [XLEN-1:0] lat_wdata, rd_buf;
    logic [3:0]  cmd;

    assign sdram_cke = 1'b1;
    assign {sdram_cs_n, sdram_ras_n, sdram_cas_n, sdram_we_n} = cmd;
    assign sdram_dqm = 2'b00;

    // Address decomposition for 16-bit SDRAM (bank[2], row[13], col[9])
    /* verilator lint_off UNUSEDSIGNAL */
    wire [23:0] half_addr = (XLEN == 64) ? {lat_addr[21:0], 2'b00} : {lat_addr[22:0], 1'b0};
    /* verilator lint_on UNUSEDSIGNAL */
    wire [1:0]  lat_bank  = half_addr[23:22];
    wire [8:0]  lat_col   = half_addr[8:0] + 9'(beat);

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            st          <= ST_INIT_WAIT;
            wait_cnt    <= 14'd10000; // 100 us power-up delay @ 100 MHz
            ref_cnt     <= 10'(REFRESH_CYC);
            ref_pend    <= 1'b0;
            beat        <= 3'd0;
            lat_we      <= 1'b0;
            lat_addr    <= 23'd0;
            lat_wdata   <= '0;
            rd_buf      <= '0;
            cmd         <= CMD_NOP;
            sdram_ba    <= 2'd0;
            sdram_a     <= 13'd0;
            sdram_dq_out <= 16'd0;
            sdram_dq_oe <= 1'b0;
            fill_we     <= 1'b0;
            fill_idx    <= '0;
            fill_tag    <= '0;
            fill_data   <= '0;
            lookup_v    <= 1'b0;
            lookup_addr <= 23'd0;
        end else begin
            cmd         <= CMD_NOP;
            sdram_dq_oe <= 1'b0;
            fill_we     <= 1'b0;
            lookup_v    <= (st == ST_IDLE) && req && !we;
            lookup_addr <= addr;

            // Periodic refresh timer
            if (ref_cnt == 10'd0) begin
                ref_cnt  <= 10'(REFRESH_CYC);
                ref_pend <= 1'b1;
            end else begin
                ref_cnt <= ref_cnt - 10'd1;
            end

            if (wait_cnt != 14'd0) begin
                wait_cnt <= wait_cnt - 14'd1;
            end else begin
                case (st)
                    ST_INIT_WAIT: begin
                        cmd      <= CMD_PRE;
                        sdram_a  <= 13'h0400; // A10=1 Precharge All
                        wait_cnt <= 14'd2;
                        st       <= ST_INIT_PRE;
                    end
                    ST_INIT_PRE: begin
                        cmd      <= CMD_REF;
                        wait_cnt <= 14'd7;
                        st       <= ST_INIT_REF1;
                    end
                    ST_INIT_REF1: begin
                        cmd      <= CMD_REF;
                        wait_cnt <= 14'd7;
                        st       <= ST_INIT_REF2;
                    end
                    ST_INIT_REF2: begin
                        cmd      <= CMD_LMR;
                        sdram_ba <= 2'd0;
                        sdram_a  <= 13'h0020; // CAS=2, sequential, burst=1
                        wait_cnt <= 14'd2;
                        st       <= ST_INIT_LMR;
                    end
                    ST_INIT_LMR: begin
                        st <= ST_IDLE;
                    end
                    ST_IDLE: begin
                        if (ref_pend) begin
                            cmd      <= CMD_REF;
                            ref_pend <= 1'b0;
                            wait_cnt <= 14'd7;
                            st       <= ST_REF;
                        end else if (req && (we || (lookup_v && lookup_addr == addr && !cache_hit))) begin
                            lat_we    <= we;
                            lat_addr  <= addr;
                            lat_wdata <= wdata;
                            beat      <= 3'd0;
                            cmd       <= CMD_ACT;
                            sdram_ba  <= (XLEN == 64) ? addr[21:20] : addr[22:21];
                            sdram_a   <= (XLEN == 64) ? addr[19:7]  : addr[20:8];
                            wait_cnt  <= 14'd2; // tRCD
                            st        <= ST_ACT;
                        end
                    end
                    ST_ACT: begin
                        st <= lat_we ? ST_WRITE : ST_READ;
                    end
                    ST_READ: begin
                        cmd      <= CMD_READ;
                        sdram_ba <= lat_bank;
                        sdram_a  <= {4'd0, lat_col};
                        wait_cnt <= 14'd2; // CAS=2
                        st       <= ST_READ_WAIT;
                    end
                    ST_READ_WAIT: begin
                        rd_buf[beat * 16 +: 16] <= sdram_dq_in;
                        if (int'(beat) + 1 >= BEATS) begin
                            cmd      <= CMD_PRE;
                            sdram_a  <= 13'h0400;
                            wait_cnt <= 14'd2;
                            st       <= ST_PRE;
                        end else begin
                            beat <= beat + 3'd1;
                            st   <= ST_READ;
                        end
                    end
                    ST_WRITE: begin
                        cmd          <= CMD_WRITE;
                        sdram_ba     <= lat_bank;
                        sdram_a      <= {4'd0, lat_col};
                        sdram_dq_out <= lat_wdata[beat * 16 +: 16];
                        sdram_dq_oe  <= 1'b1;
                        if (int'(beat) + 1 >= BEATS) begin
                            wait_cnt <= 14'd2; // tWR
                            st       <= ST_PRE;
                        end else begin
                            beat <= beat + 3'd1;
                        end
                    end
                    ST_PRE: begin
                        if (lat_we) begin
                            cmd      <= CMD_PRE;
                            sdram_a  <= 13'h0400;
                            wait_cnt <= 14'd2;
                        end
                        // Update BRAM cache on both write-through and read-miss fill
                        fill_we   <= 1'b1;
                        fill_idx  <= lat_addr[IDX_W-1:0];
                        fill_tag  <= lat_addr[22:IDX_W];
                        fill_data <= lat_we ? lat_wdata : rd_buf;
                        st        <= ST_DONE;
                    end
                    ST_REF: begin
                        st <= ST_IDLE;
                    end
                    ST_DONE: begin
                        st <= ST_IDLE;
                    end
                    default: st <= ST_IDLE;
                endcase
            end
        end
    end

    assign ready = (st == ST_IDLE && !we && cache_hit) || (st == ST_DONE);
    assign rdata = (st == ST_DONE) ? rd_buf : cache_q;
endmodule
