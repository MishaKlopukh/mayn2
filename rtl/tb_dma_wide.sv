module tb_dma_wide;
    parameter integer XLEN = 32;
    reg clk = 0, rst_n = 0, req = 0, we = 0;
    reg [2:0] reg_offset = 0;
    reg [XLEN-1:0] wdata = 0;
    wire [XLEN-1:0] rdata, sram_offset, sram_wdata;
    wire ready, sram_req, sram_we;
    wire [15:0] sram_tile;
    always #5 clk = ~clk;
    mayn_dma #(.XLEN(XLEN)) dut (
        .clk(clk), .rst_n(rst_n), .reg_req(req), .reg_we(we),
        .reg_offset(reg_offset), .reg_wdata(wdata), .reg_rdata(rdata), .reg_ready(ready),
        .sram_req(sram_req), .sram_we(sram_we), .sram_tile(sram_tile),
        .sram_offset(sram_offset), .sram_wdata(sram_wdata),
        .sram_rdata({XLEN{1'b0}}), .sram_ready(1'b1), .sram_grant(1'b1)
    );
    task write_reg(input [2:0] a, input [XLEN-1:0] v);
        begin @(negedge clk); req = 1; we = 1; reg_offset = a; wdata = v; end
    endtask
    initial begin
        repeat (2) @(negedge clk); rst_n = 1;
        write_reg(0, 32'h1234);
        write_reg(1, 32'h10005);
        write_reg(2, 2);
        write_reg(3, 2);
        @(negedge clk); req = 0; we = 0;
        if (!sram_req || !sram_we || sram_offset != 32'h10005) $fatal(1, "first wide DMA offset");
        @(negedge clk);
        if (!sram_req || sram_offset != 32'h10006) $fatal(1, "second wide DMA offset");
        @(negedge clk);
        if (sram_req) $fatal(1, "DMA did not finish");
        $display("wide DMA offsets: OK");
        $finish;
    end
endmodule
