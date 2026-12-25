// Synthesizable Parameterized Iterative MAYN Hardware Divider (Tile 0x600, XLEN = 32 or 64)
// Radix-2 shift-subtract divider (XLEN cycles/op) with cached quotient+remainder
// and bus-stall ready handshake. Zero combinational '/' or '%' operators.

module mayn_div #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [3:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    localparam int CNTW = $clog2(XLEN + 1);

    logic [XLEN-1:0] op_a, op_b;
    logic            busy_q, done_q, done_signed_q;
    logic            q_neg_q, r_neg_q;
    logic [CNTW-1:0] cnt_q;
    logic [XLEN-1:0] dvd_q, dvs_q, rem_q, quot_q;

    wire is_div_rd  = req && !we && (offset >= 4'h4) && (offset <= 4'h7);
    wire req_signed = (offset == 4'h6) || (offset == 4'h7);
    wire cache_hit  = done_q && (done_signed_q == req_signed);
    wire div_by_0   = (op_b == '0);

    // One-bit restoring step
    wire [XLEN:0]   trial_rem = {rem_q[XLEN-1:0], dvd_q[XLEN-1]};
    wire            ge_dvs    = (trial_rem >= {1'b0, dvs_q});
    wire [XLEN-1:0] next_rem  = ge_dvs ? (trial_rem[XLEN-1:0] - dvs_q) : trial_rem[XLEN-1:0];

    wire [XLEN-1:0] a_abs = (req_signed && op_a[XLEN-1]) ? (~op_a + XLEN'(1)) : op_a;
    wire [XLEN-1:0] b_abs = (req_signed && op_b[XLEN-1]) ? (~op_b + XLEN'(1)) : op_b;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            op_a          <= '0;
            op_b          <= '0;
            busy_q        <= 1'b0;
            done_q        <= 1'b0;
            done_signed_q <= 1'b0;
            q_neg_q       <= 1'b0;
            r_neg_q       <= 1'b0;
            cnt_q         <= '0;
            dvd_q         <= '0;
            dvs_q         <= '0;
            rem_q         <= '0;
            quot_q        <= '0;
        end else if (req && we) begin
            if (offset == 4'h0) begin
                op_a   <= wdata;
                done_q <= 1'b0;
                busy_q <= 1'b0;
            end else if (offset == 4'h1) begin
                op_b   <= wdata;
                done_q <= 1'b0;
                busy_q <= 1'b0;
            end
        end else if (busy_q) begin
            rem_q  <= next_rem;
            dvd_q  <= {dvd_q[XLEN-2:0], 1'b0};
            quot_q <= {quot_q[XLEN-2:0], ge_dvs};
            if (cnt_q == CNTW'(1)) begin
                busy_q <= 1'b0;
                done_q <= 1'b1;
                cnt_q  <= '0;
            end else begin
                cnt_q <= cnt_q - CNTW'(1);
            end
        end else if (is_div_rd && !div_by_0 && !cache_hit) begin
            busy_q        <= 1'b1;
            done_q        <= 1'b0;
            done_signed_q <= req_signed;
            q_neg_q       <= req_signed && (op_a[XLEN-1] ^ op_b[XLEN-1]);
            r_neg_q       <= req_signed && op_a[XLEN-1];
            dvd_q         <= a_abs;
            dvs_q         <= b_abs;
            rem_q         <= '0;
            quot_q        <= '0;
            cnt_q         <= CNTW'(XLEN);
        end
    end

    wire [XLEN-1:0] final_q = q_neg_q ? (~quot_q + XLEN'(1)) : quot_q;
    wire [XLEN-1:0] final_r = r_neg_q ? (~rem_q  + XLEN'(1)) : rem_q;

    always_comb begin
        ready = 1'b1;
        rdata = '0;
        if (is_div_rd && !div_by_0 && !cache_hit) begin
            ready = 1'b0;
        end
        case (offset)
            4'h0: rdata = op_a;
            4'h1: rdata = op_b;
            4'h2: rdata = div_by_0 ? XLEN'(1) : '0;
            4'h4: rdata = div_by_0 ? '0 : quot_q;
            4'h5: rdata = div_by_0 ? '0 : rem_q;
            4'h6: rdata = div_by_0 ? '0 : final_q;
            4'h7: rdata = div_by_0 ? '0 : final_r;
            default: rdata = '0;
        endcase
    end
endmodule
