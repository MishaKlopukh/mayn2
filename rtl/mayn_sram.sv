// Synthesizable Shared SRAM Tile with Atomic Test-and-Set LOCK at offset == WORDS

module mayn_sram #(
    parameter int XLEN  = 32,
    parameter int WORDS = 65535
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [15:0]     offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata
);
    logic [XLEN-1:0] mem [0:WORDS-1];
    logic            lock_q;

    wire is_lock = (int'(offset) == WORDS);

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            lock_q <= 1'b0;
        end else if (req) begin
            if (is_lock) begin
                if (we) lock_q <= (wdata != '0);
                else    lock_q <= 1'b1; // atomic test-and-set on read
            end else if (we) begin
                mem[offset] <= wdata;
            end
        end
    end

    always_comb begin
        if (is_lock) rdata = {{(XLEN-1){1'b0}}, lock_q};
        else         rdata = mem[offset];
    end
endmodule
