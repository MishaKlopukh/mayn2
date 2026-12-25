// Synthesizable Parameterized MAYN Local Zero-Hop ALU (XLEN = 32 or 64)
// Options:
//   HAS_MUL  = 1: include hardware multiplier (0 = omit to save 3-10 DSPs/core)
//   PIPE_MUL = 1: register op_a*op_b into DSP output register (1-cycle stall only
//                 if ALU_MUL is read immediately after writing OP_A/OP_B; removes
//                 the multiplier from the core's readback critical path!)

module mayn_alu #(
    parameter int XLEN     = 32,
    parameter bit HAS_MUL  = 1'b1,
    parameter bit PIPE_MUL = 1'b0
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            we,
    input  logic [3:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    localparam int SHBITS = $clog2(XLEN);
    logic [XLEN-1:0] op_a, op_b;
    logic [XLEN-1:0] mul_res;
    logic            mul_pend;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            op_a <= '0;
            op_b <= '0;
        end else if (we) begin
            if (offset == 4'h0) op_a <= wdata;
            if (offset == 4'h1) op_b <= wdata;
        end
    end

    generate
        if (!HAS_MUL) begin : gen_no_mul
            assign mul_res  = '0;
            assign mul_pend = 1'b0;
        end else if (PIPE_MUL) begin : gen_pipe_mul
            logic [XLEN-1:0] mul_q;
            always_ff @(posedge clk or negedge rst_n) begin
                if (!rst_n) begin
                    mul_q    <= '0;
                    mul_pend <= 1'b0;
                end else begin
                    mul_q    <= op_a * op_b;
                    mul_pend <= we && (offset == 4'h0 || offset == 4'h1);
                end
            end
            assign mul_res = mul_q;
        end else begin : gen_comb_mul
            assign mul_res  = op_a * op_b;
            assign mul_pend = 1'b0;
        end
    endgenerate

    assign ready = !(PIPE_MUL && HAS_MUL && !we && (offset == 4'h6) && mul_pend);

    always_comb begin
        case (offset)
            4'h0: rdata = op_a;
            4'h1: rdata = op_b;
            4'h2: rdata = '0;
            4'h4: rdata = op_a + op_b;
            4'h5: rdata = op_a - op_b;
            4'h6: rdata = mul_res;
            4'h7: rdata = op_a & op_b;
            4'h8: rdata = op_a | op_b;
            4'h9: rdata = op_a ^ op_b;
            4'hA: rdata = op_a << op_b[SHBITS-1:0];
            4'hB: rdata = op_a >> op_b[SHBITS-1:0];
            4'hC: rdata = $unsigned($signed(op_a) >>> op_b[SHBITS-1:0]);
            4'hD: rdata = (op_a == op_b) ? XLEN'(1) : '0;
            4'hE: rdata = ($signed(op_a) < $signed(op_b)) ? XLEN'(1) : '0;
            4'hF: rdata = (op_a < op_b) ? XLEN'(1) : '0;
            default: rdata = '0;
        endcase
    end
endmodule
