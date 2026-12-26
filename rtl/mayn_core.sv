// Synthesizable Pipelined MAYN Core (XLEN = 32 or 64)
// 2-Stage Pipeline (IF prefetch overlaps with EX/WB) via split I/D bus:
//   - Single-word immediate/register moves: 1 cycle throughput (zero fetch bubble!)
//   - Single-word indirect moves: 2 cycles
//   - Automatic pipeline flush on branches (dst == 0) or double-word fetches (SWI == 0)
//
// Area-optimized microarchitecture:
//   - 2 regfile read ports (shared between srs_q and lit_q register-source fast-path)
//   - 1 shared PC incrementer across S_FETCH0, S_FETCH1, and S_WRITEBACK overlap
//   - Reuses src_q to hold loaded data (no separate src_data_q register)

module mayn_core #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    output logic            halted,

    // Instruction fetch port (combinational / 0-wait local BRAM or stalled via imem_ready)
    output logic            imem_valid,
    output logic [XLEN-1:0] imem_addr,
    input  logic [XLEN-1:0] imem_rdata,
    input  logic            imem_ready,

    // Data memory port (local peripherals/RAM + remote NoC/arbiter)
    output logic            dmem_valid,
    output logic            dmem_we,
    output logic [XLEN-1:0] dmem_addr,
    output logic [XLEN-1:0] dmem_wdata,
    input  logic [XLEN-1:0] dmem_rdata,
    input  logic            dmem_ready,

    // Hardware interrupt interface
    input  logic            irq_req,
    input  logic [XLEN-1:0] irq_vec,
    output logic            irq_ack,
    output logic [XLEN-1:0] irq_saved_ip,
    input  logic            reti_req,
    input  logic [XLEN-1:0] reti_pc,

    // Debug register outputs
    output logic [6:0][XLEN-1:0] dbg_regs
);
    typedef enum logic [2:0] {
        S_BOOT,
        S_FETCH0,
        S_FETCH1,
        S_READ_SRC,
        S_WRITEBACK,
        S_HALT
    } state_t;

    state_t state;

    // Shadowed core registers: 0:IP, 1:RP, 2:SP, 3:FP, 4:RA, 5:RB, 6:RC
    logic [XLEN-1:0] regs [0:6];
    wire  [XLEN-1:0] sw_val = (regs[6] != '0) ? regs[4] : regs[5];

    always_comb begin
        for (int i = 0; i < 7; i++) dbg_regs[i] = regs[i];
    end

    // Latched instruction fields in EX/WB (src_q also holds loaded data after S_READ_SRC)
    logic            lit_q;
    logic [2:0]      drs_q, srs_q;
    logic [XLEN-1:0] dst_q, src_q;
    logic [XLEN-1:0] ip_next_q;

    // Combinational decode helper for incoming instruction word (imem_rdata)
    logic            dec_swi, dec_lit, dec_reg_src1;
    logic [2:0]      dec_drs, dec_srs;
    logic [XLEN-1:0] dec_dst1, dec_src1, dec_dst0;

    generate
        if (XLEN == 64) begin : gen_dec64
            assign dec_swi      = imem_rdata[63];
            assign dec_drs      = imem_rdata[62:60];
            assign dec_srs      = imem_rdata[59:57];
            assign dec_lit      = imem_rdata[56];
            // SWI absolute memory addresses use the full unsigned field.
            // Base-relative offsets and immediate values remain signed.
            wire dst_fill = imem_rdata[55] && (dec_drs != 3'd0);
            wire src_fill = imem_rdata[31] && ((dec_srs != 3'd0) || !dec_lit);
            assign dec_dst1     = {{40{dst_fill}}, imem_rdata[55:32]};
            assign dec_src1     = {{32{src_fill}}, imem_rdata[31:0]};
            assign dec_dst0     = {{8{imem_rdata[55]}},  imem_rdata[55:0]};
            assign dec_reg_src1 = (dec_srs == 3'd0) && (imem_rdata[31:3] == 29'd0);
        end else begin : gen_dec32
            assign dec_swi      = imem_rdata[31];
            assign dec_drs      = imem_rdata[30:28];
            assign dec_srs      = imem_rdata[27:25];
            assign dec_lit      = imem_rdata[24];
            wire dst_fill = imem_rdata[23] && (dec_drs != 3'd0);
            wire src_fill = imem_rdata[11] && ((dec_srs != 3'd0) || !dec_lit);
            assign dec_dst1     = {{20{dst_fill}}, imem_rdata[23:12]};
            assign dec_src1     = {{20{src_fill}}, imem_rdata[11:0]};
            assign dec_dst0     = {{8{imem_rdata[23]}},  imem_rdata[23:0]};
            assign dec_reg_src1 = (dec_srs == 3'd0) && (imem_rdata[11:3] == 9'd0);
        end
    endgenerate

    wire dec_reg_src0 = (srs_q == 3'd0) && (imem_rdata[XLEN-1:3] == '0);

    // Shared 2-port register file read:
    //   Port A: reads ~srs_q for address calc, OR src_q[2:0] when lit_q==1 in S_WRITEBACK
    //           (in S_WRITEBACK with lit_q==1, srs_q is guaranteed 0!)
    //   Port B: reads ~drs_q for dst_eff
    wire             wb_reg_lit = (state == S_WRITEBACK) && lit_q;
    wire [2:0]       rd_idx_a   = wb_reg_lit ? src_q[2:0] : ~srs_q;
    logic [XLEN-1:0] rd_val_a, drs_val;

    always_comb begin
        case (rd_idx_a)
            3'd0: rd_val_a = regs[0];
            3'd1: rd_val_a = regs[1];
            3'd2: rd_val_a = regs[2];
            3'd3: rd_val_a = regs[3];
            3'd4: rd_val_a = regs[4];
            3'd5: rd_val_a = regs[5];
            3'd6: rd_val_a = regs[6];
            default: rd_val_a = sw_val; // 3'd7 -> SW
        endcase
        drs_val = (drs_q == 3'd0) ? '0 : regs[~drs_q];
    end

    wire [XLEN-1:0] srs_val   = (srs_q == 3'd0) ? '0 : rd_val_a;
    wire [XLEN-1:0] src_eff   = src_q + srs_val;
    wire [XLEN-1:0] dst_eff   = dst_q + drs_val;
    wire [XLEN-1:0] write_val = lit_q ? rd_val_a : src_eff;

    // Lightweight upper-bit range checks (replaces full-width magnitude comparators)
    wire src_lt8 = (src_eff[XLEN-1:3] == '0);
    wire dst_lt8 = (dst_eff[XLEN-1:3] == '0);
    wire dst_is0 = dst_lt8 && (dst_eff[2:0] == 3'd0);
    wire dst_lt7 = dst_lt8 && (dst_eff[2:0] != 3'd7);

    // Single shared +1 PC incrementer across S_FETCH0, S_FETCH1, and S_WRITEBACK overlap
    wire [XLEN-1:0] pc_base = (state == S_FETCH0) ? regs[0] : ip_next_q;
    wire [XLEN-1:0] pc_next = pc_base + XLEN'(1);

    // Pipeline overlap & unified instruction-latch condition
    wire wb_completing  = (state == S_WRITEBACK) && (dst_lt8 || dmem_ready);
    wire wb_can_overlap = (state == S_WRITEBACK) && !irq_req && !reti_req && !dst_is0 &&
                          (dst_eff[15:0] != ip_next_q[15:0]) && (ip_next_q != '0);

    wire latch_insn = ((state == S_FETCH0) && (regs[0] != '0) && !irq_req && imem_ready) ||
                      (wb_completing && wb_can_overlap && imem_ready);

    // Hardware interrupt acknowledgement at clean S_FETCH0 boundary
    assign irq_ack      = (state == S_FETCH0) && (regs[0] != '0) && irq_req;
    assign irq_saved_ip = regs[0];

    // Instruction bus control
    always_comb begin
        imem_valid = 1'b0;
        imem_addr  = '0;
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
                imem_addr  = ip_next_q; // regs[0] + 1 latched on DWI entry (no adder on imem_addr!)
            end
            S_WRITEBACK: begin
                // Drive imem directly from ip_next_q (off the dst_eff adder critical path!)
                if (!irq_req && !reti_req && (ip_next_q != '0)) begin
                    imem_valid = 1'b1;
                    imem_addr  = ip_next_q;
                end
            end
            default: ;
        endcase
    end

    // Data bus control
    always_comb begin
        dmem_valid = 1'b0;
        dmem_we    = 1'b0;
        dmem_addr  = '0;
        dmem_wdata = write_val;

        if (state == S_READ_SRC && !src_lt8) begin
            dmem_valid = 1'b1;
            dmem_addr  = src_eff;
        end else if (state == S_WRITEBACK && !dst_lt8) begin
            dmem_valid = 1'b1;
            dmem_we    = 1'b1;
            dmem_addr  = dst_eff;
            dmem_wdata = write_val;
        end
    end

    assign halted = (state == S_HALT);

    // Pipelined FSM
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
            // Unified instruction decode & latch (shared by S_FETCH0 and S_WRITEBACK overlap)
            if (latch_insn) begin
                drs_q     <= dec_drs;
                srs_q     <= dec_srs;
                lit_q     <= dec_lit;
                dst_q     <= dec_swi ? dec_dst1 : dec_dst0;
                ip_next_q <= pc_next;
                if (dec_swi) begin
                    src_q <= dec_src1;
                    state <= (dec_lit && !dec_reg_src1) ? S_READ_SRC : S_WRITEBACK;
                end else begin
                    state <= S_FETCH1;
                end
            end

            case (state)
                S_BOOT: begin
                    if (imem_ready) begin
                        regs[0] <= imem_rdata;
                        state   <= (imem_rdata == '0) ? S_HALT : S_FETCH0;
                    end
                end

                S_FETCH0: begin
                    if (regs[0] == '0)   state   <= S_HALT;
                    else if (irq_req)    regs[0] <= irq_vec;
                end

                S_FETCH1: begin
                    if (imem_ready) begin
                        src_q     <= imem_rdata;
                        ip_next_q <= pc_next; // ip_next_q + 1 -> regs[0] + 2
                        state     <= (lit_q && !dec_reg_src0) ? S_READ_SRC : S_WRITEBACK;
                    end
                end

                S_READ_SRC: begin
                    if (src_lt8) begin
                        // Resolved to core register (< 8): read it in S_WRITEBACK via shared port A
                        src_q <= src_eff;
                        srs_q <= 3'd0;
                        lit_q <= 1'b1;
                        state <= S_WRITEBACK;
                    end else if (dmem_ready) begin
                        // Loaded memory word: store directly in src_q and clear lit_q/srs_q
                        src_q <= dmem_rdata;
                        srs_q <= 3'd0;
                        lit_q <= 1'b0;
                        state <= S_WRITEBACK;
                    end
                end

                S_WRITEBACK: begin
                    if (wb_completing) begin
                        regs[0] <= reti_req ? reti_pc : ip_next_q;
                        if (dst_is0) begin
                            regs[1] <= ip_next_q;
                            regs[0] <= write_val;
                        end else if (dst_lt7) begin
                            regs[dst_eff[2:0]] <= write_val;
                        end
                        if (!(wb_can_overlap && imem_ready)) begin
                            state <= S_FETCH0;
                        end
                    end
                end

                S_HALT: state <= S_HALT;
                default: state <= S_HALT;
            endcase
        end
    end
endmodule
