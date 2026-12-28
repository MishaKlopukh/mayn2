// Synthesizable Synchronous BRAM Shared SRAM Tile (Tile 0x100)
// Infers true FPGA Block RAM (RAMB36E1 / DP16KD) with 1-cycle registered read
// and atomic test-and-set LOCK at offset == WORDS (or 0xFFFF).

module mayn_sram #(
    parameter int XLEN  = 32,
    parameter int WORDS = 65535
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [XLEN-1:0] offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    localparam int AW = $clog2(WORDS);

    logic [XLEN-1:0] mem [0:WORDS-1];
    logic [XLEN-1:0] mem_q;
    logic            rd_v;
    logic [AW-1:0]   rd_a;
    logic            lock_q;

    wire is_lock = (offset == XLEN'(WORDS)) || (offset == XLEN'(16'hFFFF));
    wire rd_hit  = rd_v && (rd_a == offset[AW-1:0]);

    // Pure synchronous BRAM array (no async reset -> infers RAMB36E1 / DP16KD)
    always_ff @(posedge clk) begin
        if (req && we && !is_lock) begin
            mem[offset[AW-1:0]] <= wdata;
        end
        mem_q <= mem[offset[AW-1:0]];
    end

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            lock_q <= 1'b0;
            rd_v   <= 1'b0;
            rd_a   <= '0;
        end else begin
            if (req && is_lock) begin
                if (we) lock_q <= (wdata != '0);
                else    lock_q <= 1'b1; // atomic test-and-set on read
            end

            if (req && !we && !is_lock) begin
                rd_v <= !rd_hit;
                rd_a <= offset[AW-1:0];
            end else begin
                rd_v <= 1'b0;
            end
        end
    end

    always_comb begin
        if (is_lock) begin
            rdata = {{(XLEN-1){1'b0}}, lock_q};
            ready = 1'b1;
        end else if (we) begin
            rdata = '0;
            ready = 1'b1;
        end else begin
            rdata = mem_q;
            ready = rd_hit;
        end
    end
endmodule
