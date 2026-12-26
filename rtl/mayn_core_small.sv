// Synthesizable area-oriented MAYN core (XLEN = 32 or 64).
// ISA- and bus-compatible with mayn_core, but serializes source and
// destination address formation through one register-read mux and one adder.

module mayn_core_small #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    output logic            halted,

    output logic            imem_valid,
    output logic [XLEN-1:0] imem_addr,
    input  logic [XLEN-1:0] imem_rdata,
    input  logic            imem_ready,

    output logic            dmem_valid,
    output logic            dmem_we,
    output logic [XLEN-1:0] dmem_addr,
    output logic [XLEN-1:0] dmem_wdata,
    input  logic [XLEN-1:0] dmem_rdata,
    input  logic            dmem_ready,

    input  logic            irq_req,
    input  logic [XLEN-1:0] irq_vec,
    output logic            irq_ack,
    output logic [XLEN-1:0] irq_saved_ip,
    input  logic            reti_req,
    input  logic [XLEN-1:0] reti_pc,

    output logic [6:0][XLEN-1:0] dbg_regs
);
    typedef enum logic [2:0] {
        S_BOOT,
        S_FETCH0,
        S_FETCH1,
        S_SRC_ADDR,
        S_SRC_READ,
        S_DST_WRITE,
        S_HALT
    } state_t;

    state_t state;
    logic [XLEN-1:0] regs [0:6];
    wire  [XLEN-1:0] sw_val = (regs[6] != '0) ? regs[4] : regs[5];

    logic            lit_q;
    logic [2:0]      drs_q, srs_q;
    logic [XLEN-1:0] dst_q, src_q;
    logic [XLEN-1:0] ip_next_q;

    logic            dec_swi, dec_lit;
    logic [2:0]      dec_drs, dec_srs;
    logic [XLEN-1:0] dec_dst1, dec_src1, dec_dst0;
    generate
        if (XLEN == 64) begin : gen_dec64
            assign dec_swi  = imem_rdata[63];
            assign dec_drs  = imem_rdata[62:60];
            assign dec_srs  = imem_rdata[59:57];
            assign dec_lit  = imem_rdata[56];
            assign dec_dst1 = dec_drs == 3'd0
                            ? {40'd0, imem_rdata[55:32]}
                            : {{40{imem_rdata[55]}}, imem_rdata[55:32]};
            assign dec_src1 = dec_srs == 3'd0 && dec_lit
                            ? {32'd0, imem_rdata[31:0]}
                            : {{32{imem_rdata[31]}}, imem_rdata[31:0]};
            assign dec_dst0 = {{8{imem_rdata[55]}}, imem_rdata[55:0]};
        end else begin : gen_dec32
            assign dec_swi  = imem_rdata[31];
            assign dec_drs  = imem_rdata[30:28];
            assign dec_srs  = imem_rdata[27:25];
            assign dec_lit  = imem_rdata[24];
            assign dec_dst1 = dec_drs == 3'd0
                            ? {20'd0, imem_rdata[23:12]}
                            : {{20{imem_rdata[23]}}, imem_rdata[23:12]};
            assign dec_src1 = dec_srs == 3'd0 && dec_lit
                            ? {20'd0, imem_rdata[11:0]}
                            : {{20{imem_rdata[11]}}, imem_rdata[11:0]};
            assign dec_dst0 = {{8{imem_rdata[23]}}, imem_rdata[23:0]};
        end
    endgenerate

    always_comb begin
        for (int i = 0; i < 7; i++) dbg_regs[i] = regs[i];
    end

    // One shared register-read mux serves source base, indirect register
    // reads, and destination base in separate cycles.
    logic [2:0] read_idx;
    logic [XLEN-1:0] read_val;
    always_comb begin
        if (state == S_SRC_ADDR)       read_idx = ~srs_q;
        else if (state == S_SRC_READ) read_idx = src_q[2:0];
        else                           read_idx = ~drs_q;
        case (read_idx)
            3'd0: read_val = regs[0];
            3'd1: read_val = regs[1];
            3'd2: read_val = regs[2];
            3'd3: read_val = regs[3];
            3'd4: read_val = regs[4];
            3'd5: read_val = regs[5];
            3'd6: read_val = regs[6];
            default: read_val = sw_val;
        endcase
    end

    wire [XLEN-1:0] shared_base =
        (state == S_SRC_ADDR) ? ((srs_q == 3'd0) ? '0 : read_val) :
                                ((drs_q == 3'd0) ? '0 : read_val);
    wire [XLEN-1:0] shared_off = (state == S_SRC_ADDR) ? src_q : dst_q;
    wire [XLEN-1:0] shared_eff = shared_off + shared_base;
    wire             src_is_reg = (src_q[XLEN-1:3] == '0);
    wire             dst_is_reg = (shared_eff[XLEN-1:3] == '0);

    assign halted       = (state == S_HALT);
    assign irq_ack      = (state == S_FETCH0) && (regs[0] != '0) && irq_req;
    assign irq_saved_ip = regs[0];

    always_comb begin
        imem_valid = 1'b0;
        imem_addr  = '0;
        dmem_valid = 1'b0;
        dmem_we    = 1'b0;
        dmem_addr  = '0;
        dmem_wdata = src_q;

        case (state)
            S_BOOT: begin
                imem_valid = 1'b1;
                imem_addr  = '0;
            end
            S_FETCH0: begin
                if (regs[0] != '0 && !irq_req) begin
                    imem_valid = 1'b1;
                    imem_addr  = regs[0];
                end
            end
            S_FETCH1: begin
                imem_valid = 1'b1;
                imem_addr  = regs[0] + XLEN'(1);
            end
            S_SRC_READ: begin
                if (!src_is_reg) begin
                    dmem_valid = 1'b1;
                    dmem_addr  = src_q;
                end
            end
            S_DST_WRITE: begin
                if (!dst_is_reg) begin
                    dmem_valid = 1'b1;
                    dmem_we    = 1'b1;
                    dmem_addr  = shared_eff;
                    dmem_wdata = src_q;
                end
            end
            default: ;
        endcase
    end

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state     <= S_BOOT;
            lit_q     <= 1'b0;
            drs_q     <= 3'd0;
            srs_q     <= 3'd0;
            dst_q     <= '0;
            src_q     <= '0;
            ip_next_q <= '0;
            for (int i = 0; i < 7; i++) regs[i] <= '0;
        end else begin
            case (state)
                S_BOOT: begin
                    if (imem_ready) begin
                        regs[0] <= imem_rdata;
                        state   <= (imem_rdata == '0) ? S_HALT : S_FETCH0;
                    end
                end

                S_FETCH0: begin
                    if (regs[0] == '0) begin
                        state <= S_HALT;
                    end else if (irq_req) begin
                        regs[0] <= irq_vec;
                    end else if (imem_ready) begin
                        drs_q <= dec_drs;
                        srs_q <= dec_srs;
                        lit_q <= dec_lit;
                        if (dec_swi) begin
                            dst_q <= dec_dst1;
                            src_q <= dec_src1;
                            ip_next_q <= regs[0] + XLEN'(1);
                            state <= S_SRC_ADDR;
                        end else begin
                            dst_q <= dec_dst0;
                            ip_next_q <= regs[0] + XLEN'(2);
                            state <= S_FETCH1;
                        end
                    end
                end

                S_FETCH1: begin
                    if (imem_ready) begin
                        src_q <= imem_rdata;
                        state <= S_SRC_ADDR;
                    end
                end

                S_SRC_ADDR: begin
                    src_q <= shared_eff;
                    state <= lit_q ? S_SRC_READ : S_DST_WRITE;
                end

                S_SRC_READ: begin
                    if (src_is_reg) begin
                        src_q <= read_val;
                        state <= S_DST_WRITE;
                    end else if (dmem_ready) begin
                        src_q <= dmem_rdata;
                        state <= S_DST_WRITE;
                    end
                end

                S_DST_WRITE: begin
                    if (dst_is_reg || dmem_ready) begin
                        regs[0] <= reti_req ? reti_pc : ip_next_q;
                        if (shared_eff == '0) begin
                            regs[1] <= ip_next_q;
                            regs[0] <= src_q;
                        end else if (shared_eff < XLEN'(7)) begin
                            regs[shared_eff[2:0]] <= src_q;
                        end
                        state <= S_FETCH0;
                    end
                end

                S_HALT: state <= S_HALT;
                default: state <= S_HALT;
            endcase
        end
    end
endmodule
