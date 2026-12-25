// Synthesizable MAYN32 Single-Core SoC (SystemVerilog)
// Integrates: mayn32_core, local zero-hop ALU (0x10..0x1F), Timer (0x20..0x2F),
// UART TX/RX pins (0x30..0x3F), and 64K-word SRAM.

module mayn32_soc #(
    parameter int RAM_WORDS = 65536
) (
    input  logic        clk,
    input  logic        rst_n,
    output logic        halted,

    // External UART interface
    output logic        uart_tx_valid,
    output logic [7:0]  uart_tx_data,
    output logic        uart_rx_req,
    input  logic [7:0]  uart_rx_data,

    // External RAM loader port (active while !rst_n)
    input  logic        load_we,
    input  logic [31:0] load_addr,
    input  logic [31:0] load_wdata,

    // Debug register outputs
    output logic [31:0] dbg_regs [0:6]
);
    logic        mem_valid, mem_we, mem_ready;
    logic [31:0] mem_addr, mem_wdata, mem_rdata;

    mayn32_core u_core (
        .clk       (clk),
        .rst_n     (rst_n),
        .halted    (halted),
        .mem_valid (mem_valid),
        .mem_we    (mem_we),
        .mem_addr  (mem_addr),
        .mem_wdata (mem_wdata),
        .mem_rdata (mem_rdata),
        .mem_ready (mem_ready),
        .dbg_regs  (dbg_regs)
    );

    // Local Zero-Hop ALU (0x0010..0x001F)
    logic        alu_sel;
    logic [31:0] alu_rdata;
    assign alu_sel = mem_valid && (mem_addr >= 32'h0010) && (mem_addr <= 32'h001F);

    mayn32_alu u_alu (
        .clk    (clk),
        .rst_n  (rst_n),
        .we     (alu_sel && mem_we),
        .offset (mem_addr[3:0]),
        .wdata  (mem_wdata),
        .rdata  (alu_rdata)
    );

    // Timer (0x0020..0x002F) with blocking WAIT
    logic        tmr_sel;
    logic [31:0] tmr_cycles, tmr_wake;
    assign tmr_sel = mem_valid && (mem_addr >= 32'h0020) && (mem_addr <= 32'h002F);

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            tmr_cycles <= 32'd0;
            tmr_wake   <= 32'd0;
        end else begin
            tmr_cycles <= tmr_cycles + 32'd1;
            if (tmr_sel && mem_we && mem_addr[3:0] == 4'h1) begin
                tmr_wake <= mem_wdata;
            end
        end
    end

    // UART (0x0030..0x003F)
    logic uart_sel;
    assign uart_sel      = mem_valid && (mem_addr >= 32'h0030) && (mem_addr <= 32'h003F);
    assign uart_tx_valid = uart_sel && mem_we && (mem_addr[3:0] == 4'h0);
    assign uart_tx_data  = mem_wdata[7:0];
    assign uart_rx_req   = uart_sel && !mem_we && (mem_addr[3:0] == 4'h1);

    // On-chip SRAM
    logic [31:0] ram [0:RAM_WORDS-1];
    logic        ram_sel;
    assign ram_sel = mem_valid && !alu_sel && !tmr_sel && !uart_sel;

    always_ff @(posedge clk) begin
        if (load_we && load_addr < RAM_WORDS) begin
            ram[load_addr[15:0]] <= load_wdata;
        end else if (ram_sel && mem_we && mem_addr < RAM_WORDS) begin
            ram[mem_addr[15:0]] <= mem_wdata;
        end
    end

    // Read & Ready mux
    always_comb begin
        mem_ready = 1'b1;
        mem_rdata = 32'd0;

        if (alu_sel) begin
            mem_rdata = alu_rdata;
        end else if (tmr_sel) begin
            if (mem_addr[3:0] == 4'h0) begin
                mem_rdata = tmr_cycles;
            end else if (mem_addr[3:0] == 4'h2) begin
                mem_rdata = tmr_cycles;
                mem_ready = (tmr_cycles >= tmr_wake);
            end
        end else if (uart_sel) begin
            if (mem_addr[3:0] == 4'h1)
                mem_rdata = {24'd0, uart_rx_data};
            else if (mem_addr[3:0] == 4'h2)
                mem_rdata = 32'd1; // rx_ready=1, tx_full=0
        end else if (ram_sel && mem_addr < RAM_WORDS) begin
            mem_rdata = ram[mem_addr[15:0]];
        end
    end
endmodule
