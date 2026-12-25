// Synthesizable FPGA Top-Level Wrapper for Multi-Core MAYN SoC
// Ready for Xilinx Artix-7 (Arty A7 / Basys 3 / Nexys) or Lattice ECP5 (ULX3S / OrangeCrab).
// Connects mayn_mp_soc to physical clock, reset, 115200-baud UART pins, and status LEDs.

module mayn_fpga_top #(
    parameter int XLEN        = 32,
    parameter int N_CORES     = 4,
    parameter int LOCAL_WORDS = 4096,
    parameter int SHRAM_WORDS = 4096,
    parameter int CLK_HZ      = 100_000_000,
    parameter int BAUD        = 115_200
) (
    input  logic clk,
    input  logic rst_n,
    output logic uart_tx,
    input  logic uart_rx,
    output logic led_halted,
    output logic led_tx_act
);
    logic       soc_tx_valid, soc_rx_req;
    logic [7:0] soc_tx_data, uart_rx_byte;
    logic       uart_tx_ready, uart_rx_valid;

    mayn_mp_soc #(
        .XLEN        (XLEN),
        .N_CORES     (N_CORES),
        .N_MBOX      (4),
        .LOCAL_WORDS (LOCAL_WORDS),
        .SHRAM_WORDS (SHRAM_WORDS)
    ) u_soc (
        .clk           (clk),
        .rst_n         (rst_n),
        .all_halted    (led_halted),
        .uart_tx_valid (soc_tx_valid),
        .uart_tx_data  (soc_tx_data),
        .uart_rx_req   (soc_rx_req),
        .uart_rx_data  (uart_rx_valid ? uart_rx_byte : 8'd0),
        .load_we       (1'b0),
        .load_core     (4'd0),
        .load_addr     (16'd0),
        .load_wdata    ('0)
    );

    mayn_uart #(
        .CLK_HZ (CLK_HZ),
        .BAUD   (BAUD)
    ) u_uart (
        .clk         (clk),
        .rst_n       (rst_n),
        .tx_valid    (soc_tx_valid),
        .tx_data     (soc_tx_data),
        .tx_ready    (uart_tx_ready),
        .rx_valid    (uart_rx_valid),
        .rx_data     (uart_rx_byte),
        .rx_ack      (soc_rx_req),
        .uart_tx_pin (uart_tx),
        .uart_rx_pin (uart_rx)
    );

    assign led_tx_act = !uart_tx_ready;
endmodule
