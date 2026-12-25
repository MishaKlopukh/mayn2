// Synthesizable 2-Stage Pipelined IEEE-754 Single-Precision (binary32) FPU (Tile 0x700)
// Yosys + Verilator (-Wall) clean.
//   - FADD (0x04), FSUB (0x05), FMUL (0x06), ITOF (0x08), FTOI (0x09): 2-cycle pipelined
//   - FDIV (0x07): 25-cycle iterative restoring divider
//   - FEQ (0x0A), FLT (0x0B): 0-cycle combinational compare
// Uses bus-stall 'ready' handshake and caches the last op result until op_a/op_b changes.

module mayn_fpu #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [3:0]      offset,
    input  logic [31:0]     wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    logic [31:0] op_a, op_b;

    typedef enum logic [1:0] { F_IDLE, F_STAGE2, F_DIV } fstate_t;
    fstate_t fstate;

    // Result cache
    logic        res_valid;
    logic [3:0]  res_op;
    logic [31:0] res_q;

    // Stage-1 -> Stage-2 pipeline registers (breaks FADD/FMUL/ITOF/FTOI critical paths in half!)
    logic [3:0]  s1_op;
    logic        s1_fast;
    logic [31:0] s1_fast_val;
    logic        s1_sign;
    logic [7:0]  s1_exp;
    logic [24:0] s1_sum;
    logic        s1_same_sign;
    /* verilator lint_off UNUSEDSIGNAL */
    logic [47:0] s1_prod;
    /* verilator lint_on UNUSEDSIGNAL */
    logic [31:0] s1_mag;
    logic [4:0]  s1_msb;

    // Iterative FDIV registers
    logic [4:0]  fdiv_cnt;
    logic        fdiv_sign;
    logic [7:0]  fdiv_exp;
    logic [25:0] fdiv_rem;
    logic [23:0] fdiv_dvs;
    logic [23:0] fdiv_quot;

    wire is_pipe_op = (offset == 4'h4) || (offset == 4'h5) || (offset == 4'h6) ||
                      (offset == 4'h8) || (offset == 4'h9);
    wire is_fdiv_op = (offset == 4'h7);
    wire is_mc_rd   = req && !we && (is_pipe_op || is_fdiv_op);
    wire cache_hit  = res_valid && (res_op == offset);

    // --- Stage 1 Combinational: FADD/FSUB align + add/sub ---
    logic        add_fast, add_sr, add_same;
    logic [31:0] add_fast_v;
    logic [7:0]  add_er;
    logic [24:0] add_sum;

    always_comb begin
        logic        sa, sb;
        logic [7:0]  ea, eb, diff;
        logic [23:0] ma, mb;
        sa         = op_a[31];
        sb         = op_b[31] ^ (offset == 4'h5);
        ea         = op_a[30:23];
        eb         = op_b[30:23];
        diff       = 8'd0;
        ma         = 24'd0;
        mb         = 24'd0;
        add_fast   = 1'b0;
        add_fast_v = 32'd0;
        add_sr     = sa;
        add_er     = ea;
        add_same   = (sa == sb);
        add_sum    = 25'd0;

        if (ea == 8'd0) begin
            add_fast   = 1'b1;
            add_fast_v = {sb, op_b[30:0]};
        end else if (eb == 8'd0) begin
            add_fast   = 1'b1;
            add_fast_v = op_a;
        end else begin
            ma = {1'b1, op_a[22:0]};
            mb = {1'b1, op_b[22:0]};
            if (ea >= eb) begin
                diff   = ea - eb;
                add_er = ea;
                mb     = (diff >= 8'd24) ? 24'd0 : (mb >> diff);
            end else begin
                diff   = eb - ea;
                add_er = eb;
                ma     = (diff >= 8'd24) ? 24'd0 : (ma >> diff);
            end

            if (sa == sb) begin
                add_sr  = sa;
                add_sum = {1'b0, ma} + {1'b0, mb};
            end else if (ma >= mb) begin
                add_sr  = sa;
                add_sum = {1'b0, ma} - {1'b0, mb};
            end else begin
                add_sr  = sb;
                add_sum = {1'b0, mb} - {1'b0, ma};
            end
        end
    end

    // --- Stage 1 Combinational: ITOF magnitude + MSB scan ---
    logic [31:0] itof_mag;
    logic [4:0]  itof_msb;
    always_comb begin
        itof_mag = op_a[31] ? (~op_a + 32'd1) : op_a;
        itof_msb = 5'd0;
        for (int i = 0; i < 32; i++) begin
            if (itof_mag[i]) itof_msb = i[4:0];
        end
    end

    // --- Stage 2 Combinational: Normalize & Pack ---
    logic [31:0] s2_res;
    always_comb begin
        logic [4:0]  sh;
        logic        found;
        logic [22:0] norm_sum;
        logic [22:0] frac;
        logic [31:0] mant, mag;
        sh       = 5'd0;
        found    = 1'b0;
        norm_sum = 23'd0;
        frac     = 23'd0;
        mant     = 32'd0;
        mag      = 32'd0;
        s2_res   = 32'd0;

        case (s1_op)
            4'h4, 4'h5: begin
                if (s1_fast) begin
                    s2_res = s1_fast_val;
                end else if (s1_same_sign) begin
                    if (s1_sum[24]) s2_res = {s1_sign, s1_exp + 8'd1, s1_sum[23:1]};
                    else            s2_res = {s1_sign, s1_exp, s1_sum[22:0]};
                end else if (s1_sum == 25'd0) begin
                    s2_res = 32'd0;
                end else begin
                    sh    = 5'd0;
                    found = 1'b0;
                    for (int j = 23; j >= 0; j--) begin
                        if (s1_sum[j] && !found) begin
                            sh    = 5'(23 - j);
                            found = 1'b1;
                        end
                    end
                    if (s1_exp <= {3'd0, sh}) begin
                        s2_res = 32'd0;
                    end else begin
                        norm_sum = 23'(s1_sum << sh);
                        s2_res   = {s1_sign, s1_exp - {3'd0, sh}, norm_sum};
                    end
                end
            end

            4'h6: begin
                if (s1_fast) begin
                    s2_res = 32'd0;
                end else if (s1_prod[47]) begin
                    s2_res = {s1_sign, s1_exp + 8'd1, s1_prod[46:24]};
                end else begin
                    s2_res = {s1_sign, s1_exp, s1_prod[45:23]};
                end
            end

            4'h8: begin
                if (s1_fast) begin
                    s2_res = 32'd0;
                end else begin
                    if (s1_msb >= 5'd23) frac = 23'(s1_mag >> (s1_msb - 5'd23));
                    else                 frac = 23'(s1_mag << (5'd23 - s1_msb));
                    s2_res = {s1_sign, 8'd127 + {3'd0, s1_msb}, frac};
                end
            end

            4'h9: begin
                if (s1_fast) begin
                    s2_res = 32'd0;
                end else begin
                    mant = {8'd0, 1'b1, s1_mag[22:0]};
                    if (s1_exp >= 8'd31)      mag = 32'h7FFFFFFF;
                    else if (s1_exp >= 8'd23) mag = mant << (s1_exp - 8'd23);
                    else                      mag = mant >> (8'd23 - s1_exp);
                    s2_res = s1_sign ? (~mag + 32'd1) : mag;
                end
            end

            default: s2_res = 32'd0;
        endcase
    end

    // One-bit restoring division step for FDIV
    wire [25:0] fdiv_rem_sh = {fdiv_rem[24:0], 1'b0};
    wire        fdiv_ge     = (fdiv_rem >= {2'b00, fdiv_dvs});
    wire [25:0] fdiv_rem_nx = fdiv_ge ? ({fdiv_rem[24:0] - {1'b0, fdiv_dvs}, 1'b0}) : fdiv_rem_sh;
    wire [24:0] fdiv_q_nx   = {fdiv_quot, fdiv_ge};

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            op_a         <= 32'd0;
            op_b         <= 32'd0;
            fstate       <= F_IDLE;
            res_valid    <= 1'b0;
            res_op       <= 4'h0;
            res_q        <= 32'd0;
            s1_op        <= 4'h0;
            s1_fast      <= 1'b0;
            s1_fast_val  <= 32'd0;
            s1_sign      <= 1'b0;
            s1_exp       <= 8'd0;
            s1_sum       <= 25'd0;
            s1_same_sign <= 1'b0;
            s1_prod      <= 48'd0;
            s1_mag       <= 32'd0;
            s1_msb       <= 5'd0;
            fdiv_cnt     <= 5'd0;
            fdiv_sign    <= 1'b0;
            fdiv_exp     <= 8'd0;
            fdiv_rem     <= 26'd0;
            fdiv_dvs     <= 24'd0;
            fdiv_quot    <= 24'd0;
        end else if (req && we) begin
            if (offset == 4'h0) begin
                op_a      <= wdata;
                res_valid <= 1'b0;
                fstate    <= F_IDLE;
            end else if (offset == 4'h1) begin
                op_b      <= wdata;
                res_valid <= 1'b0;
                fstate    <= F_IDLE;
            end
        end else begin
            case (fstate)
                F_IDLE: begin
                    if (is_mc_rd && !cache_hit) begin
                        if (is_fdiv_op) begin
                            if (op_a[30:23] == 8'd0 || op_b[30:23] == 8'd0) begin
                                res_q     <= 32'd0;
                                res_op    <= 4'h7;
                                res_valid <= 1'b1;
                            end else begin
                                fdiv_sign <= op_a[31] ^ op_b[31];
                                fdiv_exp  <= op_a[30:23] + 8'd127 - op_b[30:23];
                                fdiv_rem  <= {2'b00, 1'b1, op_a[22:0]};
                                fdiv_dvs  <= {1'b1, op_b[22:0]};
                                fdiv_quot <= 24'd0;
                                fdiv_cnt  <= 5'd25;
                                fstate    <= F_DIV;
                            end
                        end else begin
                            s1_op  <= offset;
                            fstate <= F_STAGE2;
                            case (offset)
                                4'h4, 4'h5: begin
                                    s1_fast      <= add_fast;
                                    s1_fast_val  <= add_fast_v;
                                    s1_sign      <= add_sr;
                                    s1_exp       <= add_er;
                                    s1_sum       <= add_sum;
                                    s1_same_sign <= add_same;
                                end
                                4'h6: begin
                                    s1_fast <= (op_a[30:23] == 8'd0) || (op_b[30:23] == 8'd0);
                                    s1_sign <= op_a[31] ^ op_b[31];
                                    s1_exp  <= op_a[30:23] + op_b[30:23] - 8'd127;
                                    s1_prod <= {24'd0, 1'b1, op_a[22:0]} * {24'd0, 1'b1, op_b[22:0]};
                                end
                                4'h8: begin
                                    s1_fast <= (op_a == 32'd0);
                                    s1_sign <= op_a[31];
                                    s1_mag  <= itof_mag;
                                    s1_msb  <= itof_msb;
                                end
                                4'h9: begin
                                    s1_fast <= (op_a[30:23] < 8'd127);
                                    s1_sign <= op_a[31];
                                    s1_exp  <= op_a[30:23] - 8'd127;
                                    s1_mag  <= op_a;
                                end
                                default: ;
                            endcase
                        end
                    end
                end

                F_STAGE2: begin
                    res_q     <= s2_res;
                    res_op    <= s1_op;
                    res_valid <= 1'b1;
                    fstate    <= F_IDLE;
                end

                F_DIV: begin
                    fdiv_rem  <= fdiv_rem_nx;
                    fdiv_quot <= fdiv_q_nx[23:0];
                    if (fdiv_cnt == 5'd1) begin
                        fdiv_cnt  <= 5'd0;
                        res_op    <= 4'h7;
                        res_valid <= 1'b1;
                        fstate    <= F_IDLE;
                        if (fdiv_q_nx[24])
                            res_q <= {fdiv_sign, fdiv_exp, fdiv_q_nx[23:1]};
                        else
                            res_q <= {fdiv_sign, fdiv_exp - 8'd1, fdiv_q_nx[22:0]};
                    end else begin
                        fdiv_cnt <= fdiv_cnt - 5'd1;
                    end
                end

                default: fstate <= F_IDLE;
            endcase
        end
    end

    // Fast 0-cycle comparisons
    wire f32_eq = (op_a == op_b) || ((op_a[30:0] == 31'd0) && (op_b[30:0] == 31'd0));
    wire f32_lt = ((op_a[30:0] == 31'd0) && (op_b[30:0] == 31'd0)) ? 1'b0 :
                  (op_a[31] != op_b[31]) ? op_a[31] :
                  op_a[31] ? (op_a[30:0] > op_b[30:0]) : (op_a[30:0] < op_b[30:0]);

    logic [31:0] res32;
    always_comb begin
        ready = 1'b1;
        if (is_mc_rd && !cache_hit) ready = 1'b0;

        res32 = 32'd0;
        case (offset)
            4'h0: res32 = op_a;
            4'h1: res32 = op_b;
            4'h4, 4'h5, 4'h6, 4'h7, 4'h8, 4'h9: res32 = res_q;
            4'hA: res32 = {31'd0, f32_eq};
            4'hB: res32 = {31'd0, f32_lt};
            default: res32 = 32'd0;
        endcase
    end

    generate
        if (XLEN == 64) begin : gen_out64
            assign rdata = (offset == 4'h9) ? {{32{res32[31]}}, res32} : {32'd0, res32};
        end else begin : gen_out32
            assign rdata = res32;
        end
    endgenerate
endmodule
