// Synthesizable BRAM-Inferred FWFT Inter-Core FIFO Mailbox (TX stalls if full, RX stalls if empty)
// Uses a clean synchronous RAM block (no async reset on mem) + 1-word empty-push bypass
// so Yosys/Vivado infer Block RAM while keeping 0-wait First-Word-Fall-Through reads.

module mayn_mbox #(
    parameter int XLEN  = 32,
    parameter int DEPTH = 64
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [1:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    localparam int PTRW = $clog2(DEPTH);

    logic [XLEN-1:0] mem [0:DEPTH-1];
    logic [XLEN-1:0] mem_q;
    logic [PTRW-1:0] head, tail;
    logic [PTRW:0]   count;
    logic            bypass_v;
    logic [XLEN-1:0] bypass_d;

    wire empty = (count == '0);
    wire full  = (count == (PTRW+1)'(DEPTH));

    wire do_push = req &&  we && (offset == 2'h0) && !full;
    wire do_pop  = req && !we && (offset == 2'h1) && !empty;

    wire [PTRW-1:0] rd_addr = do_pop ? (head + 1'b1) : head;

    // Pure synchronous dual-port RAM (no async reset -> infers BRAM/DP16KD)
    always_ff @(posedge clk) begin
        if (do_push) mem[tail] <= wdata;
        mem_q <= mem[rd_addr];
    end

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            head     <= '0;
            tail     <= '0;
            count    <= '0;
            bypass_v <= 1'b0;
            bypass_d <= '0;
        end else begin
            if (do_push) begin
                tail  <= tail + 1'b1;
                count <= count + 1'b1;
                if (empty) begin
                    bypass_v <= 1'b1;
                    bypass_d <= wdata;
                end
            end else if (do_pop) begin
                head     <= head + 1'b1;
                count    <= count - 1'b1;
                bypass_v <= 1'b0;
            end
        end
    end

    wire [XLEN-1:0] head_word = bypass_v ? bypass_d : mem_q;

    always_comb begin
        ready = 1'b1;
        rdata = '0;
        if (req) begin
            if (we && offset == 2'h0) begin
                ready = !full;
            end else if (!we && offset == 2'h1) begin
                ready = !empty;
                rdata = head_word;
            end else if (!we && offset == 2'h2) begin
                rdata = '0;
                rdata[PTRW:0] = count;
                rdata[16]     = empty;
                rdata[17]     = full;
            end
        end
    end
endmodule
