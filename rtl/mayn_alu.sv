// Synthesizable Parameterized MAYN Local Zero-Hop ALU (XLEN = 32 or 64)

module mayn_alu #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            we,
    input  logic [3:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata
);
    localparam int SHBITS = $clog2(XLEN);
    logic [XLEN-1:0] op_a, op_b;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            op_a <= '0;
            op_b <= '0;
        end else if (we) begin
            if (offset == 4'h0) op_a <= wdata;
            if (offset == 4'h1) op_b <= wdata;
        end
    end

    always_comb begin
        case (offset)
            4'h0: rdata = op_a;
            4'h1: rdata = op_b;
            4'h2: rdata = '0;
            4'h4: rdata = op_a + op_b;
            4'h5: rdata = op_a - op_b;
            4'h6: rdata = op_a * op_b;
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
