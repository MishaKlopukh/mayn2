// Synthesizable FPGA Top-Level Wrapper for Multi-Core MAYN PC SoC
// Ready for Lattice ECP5 (ULX3S-85F) or Xilinx Artix-7 (Basys 3 / Arty A7 / Nexys).
// Connects mayn_mp_soc + hardware UART bootloader + VGA/HDMI video + PS/2 + MicroSD SPI.

`ifdef MAYN_USE_CFG
`include "mayn_soc_cfg.svh"
`else
`define MAYN_CFG_XLEN           32
`define MAYN_CFG_N_CORES        4
`define MAYN_CFG_N_MBOX         4
`define MAYN_CFG_LOCAL_WORDS    4096
`define MAYN_CFG_SHRAM_WORDS    4096
`define MAYN_CFG_HAS_DMA        1'b1
`define MAYN_CFG_N_DMA          1
`define MAYN_CFG_N_DIV          1
`define MAYN_CFG_N_FPU          1
`define MAYN_CFG_N_XALU         0
`define MAYN_CFG_N_BITOP        1
`define MAYN_CFG_N_RNG          1
`define MAYN_CFG_SMALL_CORE_MASK 0
`define MAYN_CFG_HAS_LOCAL_MUL  1'b1
`define MAYN_CFG_PIPE_LOCAL_MUL 1'b0
`define MAYN_CFG_FPU_HALF_CLK   1'b1
`define MAYN_CFG_HAS_FB         1'b1
`define MAYN_CFG_FB_COLOR_BITS  8
`define MAYN_CFG_HAS_PS2        1'b1
`define MAYN_CFG_HAS_SD         1'b1
`define MAYN_CFG_HAS_ETH        1'b0
`define MAYN_CFG_BOOT_HEX       ""
`define MAYN_CFG_WORKER_HEX     ""
`define MAYN_CFG_CLK_HZ         100_000_000
`endif

module mayn_fpga_top #(
    parameter int XLEN           = `MAYN_CFG_XLEN,
    parameter int N_CORES        = `MAYN_CFG_N_CORES,
    parameter int N_MBOX         = `MAYN_CFG_N_MBOX,
    parameter int LOCAL_WORDS    = `MAYN_CFG_LOCAL_WORDS,
    parameter int SHRAM_WORDS    = `MAYN_CFG_SHRAM_WORDS,
    parameter bit HAS_DMA        = `MAYN_CFG_HAS_DMA,
    parameter int N_DMA          = `MAYN_CFG_N_DMA,
    parameter int N_DIV          = `MAYN_CFG_N_DIV,
    parameter int N_FPU          = `MAYN_CFG_N_FPU,
    parameter int N_XALU         = `MAYN_CFG_N_XALU,
    parameter int N_BITOP        = `MAYN_CFG_N_BITOP,
    parameter int N_FIELDMUL     = `MAYN_CFG_N_FIELDMUL,
    parameter int N_RNG          = `MAYN_CFG_N_RNG,
    parameter logic [N_CORES-1:0] SMALL_CORE_MASK = N_CORES'(`MAYN_CFG_SMALL_CORE_MASK),
    parameter bit HAS_LOCAL_MUL  = `MAYN_CFG_HAS_LOCAL_MUL,
    parameter bit PIPE_LOCAL_MUL = `MAYN_CFG_PIPE_LOCAL_MUL,
    parameter bit FPU_HALF_CLK   = `MAYN_CFG_FPU_HALF_CLK,
    parameter bit HAS_FB         = `MAYN_CFG_HAS_FB,
    parameter int FB_COLOR_BITS  = `MAYN_CFG_FB_COLOR_BITS,
    parameter bit HAS_PS2        = `MAYN_CFG_HAS_PS2,
    parameter bit HAS_SD         = `MAYN_CFG_HAS_SD,
    parameter bit HAS_ETH        = `MAYN_CFG_HAS_ETH,
    parameter     BOOT_HEX       = `MAYN_CFG_BOOT_HEX,
    parameter     WORKER_HEX     = `MAYN_CFG_WORKER_HEX,
    parameter int CLK_HZ         = `MAYN_CFG_CLK_HZ,
    parameter int BAUD           = 115_200
) (
    input  logic       clk,
    input  logic       pix_clk,
    input  logic       rst_n,
    input  logic       boot_enable,

    // USB-UART Console + Hardware Program Loader
    output logic       uart_tx,
    input  logic       uart_rx,

    // Video Out (640x480 @ 60Hz -> direct VGA DAC or feed 3x mayn_tmds for HDMI)
    output logic       vid_hsync,
    output logic       vid_vsync,
    output logic       vid_de,
    output logic [7:0] vid_r,
    output logic [7:0] vid_g,
    output logic [7:0] vid_b,

    // PS/2 Keyboard
    input  logic       ps2_clk,
    input  logic       ps2_data,

    // MicroSD SPI
    output logic       sd_sclk,
    output logic       sd_mosi,
    input  logic       sd_miso,
    output logic       sd_cs_n,

    // Status LEDs
    output logic       led_halted,
    output logic       led_tx_act,
    output logic       led_boot
);
    logic            soc_tx_valid, soc_rx_req;
    logic [7:0]      soc_tx_data, uart_rx_byte;
    logic            uart_tx_ready, uart_rx_valid;

    logic            boot_active, boot_rx_ack;
    logic            load_we;
    logic [3:0]      load_core;
    logic [15:0]     load_addr;
    logic [XLEN-1:0] load_wdata;

    mayn_uart_boot #(.XLEN(XLEN)) u_boot (
        .clk         (clk),
        .rst_n       (rst_n),
        .rx_valid    (uart_rx_valid),
        .rx_data     (uart_rx_byte),
        .rx_ack_boot (boot_rx_ack),
        .boot_enable (boot_enable),
        .boot_active (boot_active),
        .load_we     (load_we),
        .load_core   (load_core),
        .load_addr   (load_addr),
        .load_wdata  (load_wdata)
    );

    mayn_mp_soc #(
        .XLEN           (XLEN),
        .N_CORES        (N_CORES),
        .N_MBOX         (N_MBOX),
        .LOCAL_WORDS    (LOCAL_WORDS),
        .SHRAM_WORDS    (SHRAM_WORDS),
        .HAS_DMA        (HAS_DMA),
        .N_DMA          (N_DMA),
        .N_DIV          (N_DIV),
        .N_FPU          (N_FPU),
        .N_XALU         (N_XALU),
        .N_BITOP        (N_BITOP),
        .N_FIELDMUL     (N_FIELDMUL),
        .SMALL_CORE_MASK(SMALL_CORE_MASK),
        .HAS_LOCAL_MUL  (HAS_LOCAL_MUL),
        .PIPE_LOCAL_MUL (PIPE_LOCAL_MUL),
        .FPU_HALF_CLK   (FPU_HALF_CLK),
        .HAS_FB         (HAS_FB),
        .FB_COLOR_BITS  (FB_COLOR_BITS),
        .HAS_PS2        (HAS_PS2),
        .HAS_SD         (HAS_SD),
        .HAS_ETH        (HAS_ETH),
        .BOOT_HEX       (BOOT_HEX),
        .WORKER_HEX     (WORKER_HEX)
    ) u_soc (
        .clk           (clk),
        .rst_n         (rst_n && !boot_active),
        .all_halted    (led_halted),
        .uart_tx_valid (soc_tx_valid),
        .uart_tx_data  (soc_tx_data),
        .uart_rx_req   (soc_rx_req),
        .uart_rx_data  (uart_rx_valid ? uart_rx_byte : 8'd0),
        .pix_clk       (pix_clk),
        .vid_hsync     (vid_hsync),
        .vid_vsync     (vid_vsync),
        .vid_de        (vid_de),
        .vid_r         (vid_r),
        .vid_g         (vid_g),
        .vid_b         (vid_b),
        .ps2_clk       (ps2_clk),
        .ps2_data      (ps2_data),
        .sd_sclk       (sd_sclk),
        .sd_mosi       (sd_mosi),
        .sd_miso       (sd_miso),
        .sd_cs_n       (sd_cs_n),
        .eth_tx_valid  (),
        .eth_tx_data   (),
        .eth_tx_last   (),
        .eth_tx_ready  (1'b1),
        .eth_rx_valid  (1'b0),
        .eth_rx_data   (8'd0),
        .eth_rx_last   (1'b0),
        .eth_rx_ready  (),
        .load_we       (load_we),
        .load_core     (load_core),
        .load_addr     (load_addr),
        .load_wdata    (load_wdata)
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
        .rx_ack      (boot_rx_ack || (!boot_active && soc_rx_req)),
        .uart_tx_pin (uart_tx),
        .uart_rx_pin (uart_rx)
    );

    assign led_tx_act = !uart_tx_ready;
    assign led_boot   = boot_active;
endmodule
