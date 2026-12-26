// Synthesizable MAYN32 Core (SystemVerilog)
// Implements docs/ISA32.md with valid/ready synchronous memory bus.
// Boots automatically by reading initial IP from MEM[0] after reset.

module mayn32_core (
    input  logic        clk,
    input  logic        rst_n,
    output logic        halted,

    // Synchronous word-addressed memory bus with ready/stall backpressure
    output logic        mem_valid,
    output logic        mem_we,
    output logic [31:0] mem_addr,
    output logic [31:0] mem_wdata,
    input  logic [31:0] mem_rdata,
    input  logic        mem_ready,

    // Debug register outputs
    output logic [31:0] dbg_regs [0:6]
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
    logic [31:0] regs [0:6];
    wire  [31:0] sw_val = (regs[6] != 32'd0) ? regs[4] : regs[5];

    always_comb begin
        for (int i = 0; i < 7; i++) dbg_regs[i] = regs[i];
    end

    // Latched instruction fields
    logic        lit_q;
    logic [2:0]  drs_q, srs_q;
    logic [31:0] dst_q, src_q;
    logic [31:0] ip_next_q;
    logic [31:0] src_data_q;

    // Combinational effective address & value computation
    logic [31:0] srs_val, drs_val, src_eff, dst_eff, write_val;

    always_comb begin
        srs_val = (srs_q == 3'd0) ? 32'd0 : regs[~srs_q];
        drs_val = (drs_q == 3'd0) ? 32'd0 : regs[~drs_q];
        src_eff = src_q + srs_val;
        dst_eff = dst_q + drs_val;

        if (lit_q) begin
            if (src_eff < 32'd7)
                write_val = regs[src_eff[2:0]];
            else if (src_eff == 32'd7)
                write_val = sw_val;
            else
                write_val = src_data_q;
        end else begin
            write_val = src_eff;
        end
    end

    // Bus control
    always_comb begin
        mem_valid = 1'b0;
        mem_we    = 1'b0;
        mem_addr  = 32'd0;
        mem_wdata = write_val;

        case (state)
            S_BOOT: begin
                mem_valid = 1'b1;
                mem_addr  = 32'd0;
            end
            S_FETCH0: begin
                if (regs[0] != 32'd0) begin
                    mem_valid = 1'b1;
                    mem_addr  = regs[0];
                end
            end
            S_FETCH1: begin
                mem_valid = 1'b1;
                mem_addr  = regs[0] + 32'd1;
            end
            S_READ_SRC: begin
                if (src_eff >= 32'd8) begin
                    mem_valid = 1'b1;
                    mem_addr  = src_eff;
                end
            end
            S_WRITEBACK: begin
                if (dst_eff >= 32'd8) begin
                    mem_valid = 1'b1;
                    mem_we    = 1'b1;
                    mem_addr  = dst_eff;
                    mem_wdata = write_val;
                end
            end
            default: ;
        endcase
    end

    assign halted = (state == S_HALT);

    // Control FSM
    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state      <= S_BOOT;
            lit_q      <= 1'b0;
            drs_q      <= 3'd0;
            srs_q      <= 3'd0;
            dst_q      <= 32'd0;
            src_q      <= 32'd0;
            ip_next_q  <= 32'd0;
            src_data_q <= 32'd0;
            for (int i = 0; i < 7; i++) regs[i] <= 32'd0;
        end else begin
            case (state)
                S_BOOT: begin
                    if (mem_ready) begin
                        regs[0] <= mem_rdata;
                        state   <= (mem_rdata == 32'd0) ? S_HALT : S_FETCH0;
                    end
                end

                S_FETCH0: begin
                    if (regs[0] == 32'd0) begin
                        state <= S_HALT;
                    end else if (mem_ready) begin
                        drs_q <= mem_rdata[30:28];
                        srs_q <= mem_rdata[27:25];
                        lit_q <= mem_rdata[24];

                        if (mem_rdata[31]) begin
                            // 32-bit single-word instruction (DST:12, SRC:12)
                            dst_q     <= (mem_rdata[30:28] == 3'd0)
                                       ? {20'd0, mem_rdata[23:12]}
                                       : {{20{mem_rdata[23]}}, mem_rdata[23:12]};
                            src_q     <= ((mem_rdata[27:25] == 3'd0) && mem_rdata[24])
                                       ? {20'd0, mem_rdata[11:0]}
                                       : {{20{mem_rdata[11]}}, mem_rdata[11:0]};
                            ip_next_q <= regs[0] + 32'd1;
                            state     <= mem_rdata[24] ? S_READ_SRC : S_WRITEBACK;
                        end else begin
                            // 64-bit double-word instruction (DST:24 + SRC:32)
                            dst_q     <= {{8{mem_rdata[23]}}, mem_rdata[23:0]};
                            ip_next_q <= regs[0] + 32'd2;
                            state     <= S_FETCH1;
                        end
                    end
                end

                S_FETCH1: begin
                    if (mem_ready) begin
                        src_q <= mem_rdata;
                        state <= lit_q ? S_READ_SRC : S_WRITEBACK;
                    end
                end

                S_READ_SRC: begin
                    if (src_eff < 32'd8) begin
                        state <= S_WRITEBACK;
                    end else if (mem_ready) begin
                        src_data_q <= mem_rdata;
                        state      <= S_WRITEBACK;
                    end
                end

                S_WRITEBACK: begin
                    if (dst_eff < 32'd8 || mem_ready) begin
                        regs[0] <= ip_next_q;
                        if (dst_eff == 32'd0) begin
                            regs[1] <= ip_next_q;
                            regs[0] <= write_val;
                        end else if (dst_eff < 32'd7) begin
                            regs[dst_eff[2:0]] <= write_val;
                        end
                        state <= S_FETCH0;
                    end
                end

                S_HALT: begin
                    state <= S_HALT;
                end

                default: state <= S_HALT;
            endcase
        end
    end
endmodule
