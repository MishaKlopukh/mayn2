// Synthesizable Multi-Core Pipelined MAYN SoC (XLEN = 32 or 64, N_CORES = 4)
// Features:
//   - N_CORES pipelined mayn_core tiles, each with local dual-port SRAM, ALU, Muxer, Timer
//   - Round-robin remote arbiter supporting BOTH data and instruction fetches to Shared SRAM
//   - Shared SRAM (tile 0x100) with atomic test-and-set LOCK at offset 65535
//   - 4 Inter-core FIFO Mailboxes (tiles 0x200..0x203)
//   - Local UART on Core 0 (0x30..0x3F) + Shared UART (tile 0x300)

module mayn_mp_soc #(
    parameter int XLEN           = 32,
    parameter int N_CORES        = 4,
    parameter int N_MBOX         = 4,
    parameter int LOCAL_WORDS    = 65536,
    parameter int SHRAM_WORDS    = 65535,
    parameter bit HAS_DMA        = 1'b1,
    parameter int N_DMA          = HAS_DMA ? 1 : 0,
    parameter int N_DIV          = 1,
    parameter int N_FPU          = 1,
    parameter int N_XALU         = 0,
    parameter int N_BITOP        = 1,
    parameter int N_FIELDMUL     = 1,
    parameter int N_RNG          = 1,
    parameter logic [N_CORES-1:0] SMALL_CORE_MASK = '0,
    parameter bit HAS_LOCAL_MUL  = 1'b1,
    parameter bit PIPE_LOCAL_MUL = 1'b0,
    parameter bit FPU_HALF_CLK   = 1'b0,
    parameter bit HAS_FB         = 1'b1,
    parameter int FB_COLOR_BITS  = 8,
    parameter bit HAS_PS2        = 1'b1,
    parameter bit HAS_SD         = 1'b1,
    parameter bit HAS_ETH        = 1'b1,
    parameter bit SIM_BLK        = 1'b0,
    parameter     BOOT_HEX       = "",
    parameter     WORKER_HEX     = ""
) (
    input  logic            clk,
    input  logic            rst_n,
    output logic            all_halted,

    // External UART interface (Core 0 local + Shared UART tile 0x300)
    output logic            uart_tx_valid,
    output logic [7:0]      uart_tx_data,
    output logic            uart_rx_req,
    input  logic [7:0]      uart_rx_data,

    // Display Video Scanout (Tile 0x800, 640x480 @ 60Hz)
    input  logic            pix_clk,
    output logic            vid_hsync,
    output logic            vid_vsync,
    output logic            vid_de,
    output logic [7:0]      vid_r,
    output logic [7:0]      vid_g,
    output logic [7:0]      vid_b,

    // PS/2 HID Input (Tile 0x900)
    input  logic            ps2_clk,
    input  logic            ps2_data,

    // MicroSD SPI Storage (Tile 0x400)
    output logic            sd_sclk,
    output logic            sd_mosi,
    input  logic            sd_miso,
    output logic            sd_cs_n,

    // Simulation Block Device Interface (Tile 0x400 when SIM_BLK=1)
    output logic            blk_req,
    output logic            blk_we,
    output logic [9:0]      blk_offset,
    output logic [XLEN-1:0] blk_wdata,
    input  logic [XLEN-1:0] blk_rdata,

    // External per-core RAM loader port (active while !rst_n)
    input  logic            load_we,
    input  logic [3:0]      load_core,
    input  logic [15:0]     load_addr,
    input  logic [XLEN-1:0] load_wdata
);
    localparam int WIN_BITS = (XLEN == 64) ? 48 : 20;
    localparam int SEL_BITS = (XLEN == 64) ? 8 : 4;
    localparam int NWIN = (XLEN == 64) ? 255 : 15;
    localparam logic [XLEN-1:0] WIN_SIZE = XLEN'(1) << WIN_BITS;

    // Per-core signals
    logic [N_CORES-1:0] core_halted;
    assign all_halted = &core_halted;

    logic            imem_valid [0:N_CORES-1];
    logic [XLEN-1:0] imem_addr  [0:N_CORES-1];
    logic [XLEN-1:0] imem_rdata [0:N_CORES-1];
    logic            imem_ready [0:N_CORES-1];

    logic            dmem_valid [0:N_CORES-1];
    logic            dmem_we    [0:N_CORES-1];
    logic [XLEN-1:0] dmem_addr  [0:N_CORES-1];
    logic [XLEN-1:0] dmem_wdata [0:N_CORES-1];
    logic [XLEN-1:0] dmem_rdata [0:N_CORES-1];
    logic            dmem_ready [0:N_CORES-1];

    logic [NWIN-1:0][11:0] win_tile [0:N_CORES-1];
    logic [NWIN-1:0][XLEN-1:0] win_base [0:N_CORES-1];
    logic [NWIN-1:0] win_valid [0:N_CORES-1];

    // Remote arbiter request per master (cores 0..N_CORES-1 + DMA at N_CORES)
    // HAS_DMA supplies the legacy default when N_DMA is not overridden.
    wire _unused_has_dma = HAS_DMA;
    localparam int N_DMA_A   = (N_DMA > 0) ? N_DMA : 1;
    localparam int N_MASTERS = N_CORES + N_DMA;
    localparam int DMA_MID_BASE = N_CORES;
    logic [N_MASTERS-1:0] rem_req;
    logic                 rem_is_dmem [0:N_CORES-1];
    logic                 rem_we      [0:N_MASTERS-1];
    logic [11:0]          rem_tile    [0:N_MASTERS-1];
    logic [XLEN-1:0]      rem_offset  [0:N_MASTERS-1];
    logic [XLEN-1:0]      rem_wdata   [0:N_MASTERS-1];

    // Per-tile parallel crossbar grant signals (eliminates single-bus contention!)
    localparam int CIDW    = (N_MASTERS <= 1) ? 1 : $clog2(N_MASTERS);
    localparam int N_MB_A  = (N_MBOX > 0) ? N_MBOX : 1;
    localparam int N_DIV_A = (N_DIV  > 0) ? N_DIV  : 1;
    localparam int N_FPU_A = (N_FPU  > 0) ? N_FPU  : 1;
    localparam int N_XA_A  = (N_XALU > 0) ? N_XALU : 1;
    localparam int N_BO_A  = (N_BITOP > 0) ? N_BITOP : 1;
    localparam int N_RNG_A = (N_RNG > 0) ? N_RNG : 1;
    localparam int N_FM_A  = (N_FIELDMUL > 0) ? N_FIELDMUL : 1;
    logic [CIDW-1:0] rr_ptr;

    logic               sram_gnt_v, shuart_gnt_v, sd_gnt_v, fb_gnt_v, ps2_gnt_v, eth_gnt_v, sys_gnt_v;
    logic [CIDW-1:0]    sram_gnt_id, shuart_gnt_id, sd_gnt_id, fb_gnt_id, ps2_gnt_id, eth_gnt_id, sys_gnt_id;
    logic [N_DMA_A-1:0] dma_gnt_v;
    logic [CIDW-1:0]    dma_gnt_id  [0:N_DMA_A-1];
    logic [N_MB_A-1:0]  mb_gnt_v;
    logic [CIDW-1:0]    mb_gnt_id   [0:N_MB_A-1];
    logic [N_DIV_A-1:0] div_gnt_v;
    logic [CIDW-1:0]    div_gnt_id  [0:N_DIV_A-1];
    logic [N_FPU_A-1:0] fpu_gnt_v;
    logic [CIDW-1:0]    fpu_gnt_id  [0:N_FPU_A-1];
    logic [N_XA_A-1:0]  xalu_gnt_v;
    logic [CIDW-1:0]    xalu_gnt_id [0:N_XA_A-1];
    logic [N_BO_A-1:0]  bitop_gnt_v;
    logic [CIDW-1:0]    bitop_gnt_id [0:N_BO_A-1];
    logic [N_RNG_A-1:0] rng_gnt_v;
    logic [CIDW-1:0]    rng_gnt_id [0:N_RNG_A-1];
    logic [N_FM_A-1:0]  fm_gnt_v;
    logic [CIDW-1:0]    fm_gnt_id [0:N_FM_A-1];
    logic [XLEN-1:0]    cctrl_rdata  [0:N_CORES-1];
    wire [15:0]         sys_offset = rem_offset[sys_gnt_id][15:0];
    wire                sys_core_sel = (sys_offset >= 16'h0100) && (sys_offset < 16'h1000);
    wire [7:0]          sys_core_num = sys_offset[12:5] - 8'd8;
    wire [4:0]          sys_core_reg = sys_offset[4:0];

    logic [XLEN-1:0] rem_rdata_c [0:N_MASTERS-1];
    logic            rem_ready_c [0:N_MASTERS-1];

    // Core 0 local UART signals
    logic       c0_uart_tx_v, c0_uart_rx_req;
    logic [7:0] c0_uart_tx_d;

    // DMA Engines (Tiles 0x500..0x500+N_DMA-1) as autonomous masters on rem_* tile fabric
    logic [XLEN-1:0] dma_reg_rdata [0:N_DMA_A-1];
    logic            dma_reg_ready [0:N_DMA_A-1];
    logic            dma_sram_req  [0:N_DMA_A-1];
    logic            dma_sram_we   [0:N_DMA_A-1];
    logic [15:0]     dma_sram_tile [0:N_DMA_A-1];
    logic [XLEN-1:0] dma_sram_offset [0:N_DMA_A-1];
    logic [XLEN-1:0] dma_sram_wdata  [0:N_DMA_A-1];

    logic [N_DMA_A-1:0] lram_ack [0:N_CORES-1];
    logic [XLEN-1:0] lram_reply [0:N_CORES-1];

    // Instantiate N_CORES tiles
    genvar c;
    generate
        for (c = 0; c < N_CORES; c++) begin : gen_core
            logic [6:0][XLEN-1:0] dbg_unused;

            // Per-core Control & IPI state, exposed through Tile 0x380.
            logic        core_sw_rst;
            logic [15:0] cctrl_load_addr;
            wire         core_rst_n  = rst_n && !core_sw_rst;
            wire         cctrl_sel   = sys_gnt_v && sys_core_sel && (sys_core_num == c);
            wire         cctrl_wr    = cctrl_sel && rem_we[sys_gnt_id];
            wire [4:0]   cctrl_off   = sys_core_reg;
            wire [XLEN-1:0] cctrl_wd = rem_wdata[sys_gnt_id];
            wire         cctrl_ld_we = cctrl_wr && (cctrl_off == 5'h07);

            // Per-core Interrupt Controller (0x0038..0x003F)
            logic [XLEN-1:0] int_vec, int_enable, int_pend, int_period, int_cnt, int_saved_ip;
            /* verilator lint_off UNUSEDSIGNAL */
            logic [XLEN-1:0] int_fault_vec;
            /* verilator lint_on UNUSEDSIGNAL */
            logic [XLEN-1:0] int_fault_addr;
            logic            int_in_irq, core_irq_ack;
            logic [XLEN-1:0] core_irq_saved_ip;
            wire             core_irq_req  = !int_in_irq && (int_vec != '0) && ((int_pend & int_enable) != '0);
            logic            core_reti_req;

            if (SMALL_CORE_MASK[c]) begin : gen_small_impl
                mayn_core_small #(.XLEN(XLEN)) u_core (
                    .clk          (clk),
                    .rst_n        (core_rst_n),
                    .halted       (core_halted[c]),
                    .imem_valid   (imem_valid[c]),
                    .imem_addr    (imem_addr[c]),
                    .imem_rdata   (imem_rdata[c]),
                    .imem_ready   (imem_ready[c]),
                    .dmem_valid   (dmem_valid[c]),
                    .dmem_we      (dmem_we[c]),
                    .dmem_addr    (dmem_addr[c]),
                    .dmem_wdata   (dmem_wdata[c]),
                    .dmem_rdata   (dmem_rdata[c]),
                    .dmem_ready   (dmem_ready[c]),
                    .irq_req      (core_irq_req),
                    .irq_vec      (int_vec),
                    .irq_ack      (core_irq_ack),
                    .irq_saved_ip (core_irq_saved_ip),
                    .reti_req     (core_reti_req),
                    .reti_pc      (dmem_wdata[c]),
                    .dbg_regs     (dbg_unused)
                );
            end else begin : gen_default_impl
                mayn_core #(.XLEN(XLEN)) u_core (
                    .clk          (clk),
                    .rst_n        (core_rst_n),
                    .halted       (core_halted[c]),
                    .imem_valid   (imem_valid[c]),
                    .imem_addr    (imem_addr[c]),
                    .imem_rdata   (imem_rdata[c]),
                    .imem_ready   (imem_ready[c]),
                    .dmem_valid   (dmem_valid[c]),
                    .dmem_we      (dmem_we[c]),
                    .dmem_addr    (dmem_addr[c]),
                    .dmem_wdata   (dmem_wdata[c]),
                    .dmem_rdata   (dmem_rdata[c]),
                    .dmem_ready   (dmem_ready[c]),
                    .irq_req      (core_irq_req),
                    .irq_vec      (int_vec),
                    .irq_ack      (core_irq_ack),
                    .irq_saved_ip (core_irq_saved_ip),
                    .reti_req     (core_reti_req),
                    .reti_pc      (dmem_wdata[c]),
                    .dbg_regs     (dbg_unused)
                );
            end

            // Local SRAM (true synchronous dual-port BRAM: infers RAMB36E1 / DP16KD!)
            localparam int LAW = $clog2(LOCAL_WORDS);
            logic [XLEN-1:0] lram [0:LOCAL_WORDS-1];
            logic [XLEN-1:0] lram_iq, lram_dq;
            logic            lram_iv, lram_dv;
            logic [LAW-1:0]  lram_ia, lram_da;

            wire d_local = dmem_valid[c] && (dmem_addr[c] < WIN_SIZE);
            wire i_local = imem_valid[c] && (imem_addr[c] < WIN_SIZE);

            wire mux_sel  = d_local && (dmem_addr[c] >= XLEN'(8))  && (dmem_addr[c] <= XLEN'(15));
            wire alu_sel  = d_local && (dmem_addr[c] >= XLEN'(16)) && (dmem_addr[c] <= XLEN'(31));
            wire tmr_sel  = d_local && (dmem_addr[c] >= XLEN'(32)) && (dmem_addr[c] <= XLEN'(47));
            wire uart_sel = d_local && (dmem_addr[c] >= XLEN'(48)) && (dmem_addr[c] <= XLEN'(55));
            wire intc_sel = d_local && (dmem_addr[c] >= XLEN'(56)) && (dmem_addr[c] <= XLEN'(63));
            wire portal_range = d_local && (dmem_addr[c] >= XLEN'(12'hE00)) &&
                                (dmem_addr[c] <= XLEN'(12'hEFF));
            wire portal_cfg_sel = mux_sel && (dmem_addr[c][2:0] >= 3'h6);
            assign core_reti_req = intc_sel && dmem_we[c] && (dmem_addr[c][2:0] == 3'h6) && (dmem_wdata[c] != '0);

            logic [XLEN-1:0] mux_rdata, portal_cfg_rdata, alu_rdata;
            logic portal_valid;
            logic [11:0] portal_tile;
            logic [15:0] portal_offset;

            mayn_muxer #(
                .XLEN       (XLEN),
                .CORE_ID    (c),
                .CORE_COUNT (N_CORES)
            ) u_mux (
                .clk       (clk),
                .rst_n     (core_rst_n),
                .we        (mux_sel && !portal_cfg_sel && dmem_we[c]),
                .offset    (dmem_addr[c][2:0]),
                .wdata     (dmem_wdata[c]),
                .rdata     (mux_rdata),
                .win_tile  (win_tile[c]),
                .win_base  (win_base[c]),
                .win_valid (win_valid[c])
            );

            mayn_portals #(.XLEN(XLEN)) u_portals (
                .clk           (clk),
                .rst_n         (core_rst_n),
                .cfg_we        (portal_cfg_sel && dmem_we[c]),
                .cfg_sel       (dmem_addr[c][0]),
                .cfg_wdata     (dmem_wdata[c]),
                .cfg_rdata     (portal_cfg_rdata),
                .access_addr   (dmem_addr[c][7:0]),
                .access_valid  (portal_valid),
                .access_tile   (portal_tile),
                .access_offset (portal_offset)
            );
            wire portal_sel = portal_range && portal_valid;
            wire ram_sel = d_local && !mux_sel && !alu_sel && !tmr_sel &&
                           !uart_sel && !intc_sel && !portal_sel;

            logic alu_ready;
            mayn_alu #(
                .XLEN     (XLEN),
                .HAS_MUL  (HAS_LOCAL_MUL),
                .PIPE_MUL (PIPE_LOCAL_MUL)
            ) u_alu (
                .clk    (clk),
                .rst_n  (core_rst_n),
                .we     (alu_sel && dmem_we[c]),
                .offset (dmem_addr[c][3:0]),
                .wdata  (dmem_wdata[c]),
                .rdata  (alu_rdata),
                .ready  (alu_ready)
            );

            // Local Timer + Periodic INTC + shared remote Core Control & IPI.
            logic [XLEN-1:0] tmr_cycles, tmr_wake;
            always_ff @(posedge clk or negedge rst_n) begin
                if (!rst_n) begin
                    core_sw_rst     <= 1'b0;
                    cctrl_load_addr <= 16'd0;
                    tmr_cycles      <= '0;
                    tmr_wake        <= '0;
                    int_vec         <= '0;
                    int_enable      <= '0;
                    int_pend        <= '0;
                    int_period      <= '0;
                    int_cnt         <= '0;
                    int_saved_ip    <= '0;
                    int_fault_vec   <= '0;
                    int_fault_addr  <= '0;
                    int_in_irq      <= 1'b0;
                end else begin
                    // Per-core block writes through shared System Control.
                    if (cctrl_wr) begin
                        case (cctrl_off)
                            5'h00: core_sw_rst     <= cctrl_wd[0];
                            5'h02: int_pend        <= int_pend | cctrl_wd;
                            5'h04: int_vec         <= cctrl_wd;
                            5'h05: int_enable      <= cctrl_wd;
                            5'h06: cctrl_load_addr <= cctrl_wd[15:0];
                            5'h07: cctrl_load_addr <= cctrl_load_addr + 16'd1;
                            default: ;
                        endcase
                    end

                    if (core_sw_rst) begin
                        tmr_cycles   <= '0;
                        tmr_wake     <= '0;
                        int_pend     <= '0;
                        int_period   <= '0;
                        int_cnt      <= '0;
                        int_saved_ip <= '0;
                        int_in_irq   <= 1'b0;
                    end else begin
                        tmr_cycles <= tmr_cycles + XLEN'(1);
                        if (tmr_sel && dmem_we[c] && dmem_addr[c][3:0] == 4'h1) begin
                            tmr_wake <= dmem_wdata[c];
                        end

                        // Periodic timer IRQ (bit 0)
                        if (int_period != '0 && !core_halted[c]) begin
                            if (int_cnt + XLEN'(1) >= int_period) begin
                                int_cnt     <= '0;
                                int_pend[0] <= 1'b1;
                            end else begin
                                int_cnt <= int_cnt + XLEN'(1);
                            end
                        end

                        // Interrupt taken by core
                        if (core_irq_ack) begin
                            int_saved_ip <= core_irq_saved_ip;
                            int_in_irq   <= 1'b1;
                        end

                        // Local INTC register writes (0x38..0x3E)
                        if (intc_sel && dmem_we[c]) begin
                            case (dmem_addr[c][2:0])
                                3'h0: int_vec    <= dmem_wdata[c];
                                3'h1: int_enable <= dmem_wdata[c];
                                3'h2: int_pend   <= int_pend & ~dmem_wdata[c];
                                3'h3: begin int_period <= dmem_wdata[c]; int_cnt <= '0; end
                                3'h4: int_pend   <= int_pend | dmem_wdata[c];
                                3'h6: int_in_irq <= 1'b0;
                                3'h7: int_fault_vec <= dmem_wdata[c];
                                default: ;
                            endcase
                        end
                    end
                end
            end

            // Per-core block read mux for shared System Control.
            always_comb begin
                case (cctrl_off)
                    5'h00: cctrl_rdata[c] = {{(XLEN-1){1'b0}}, core_sw_rst};
                    5'h01: cctrl_rdata[c] = {{(XLEN-1){1'b0}}, core_halted[c]};
                    5'h03: cctrl_rdata[c] = int_pend;
                    5'h04: cctrl_rdata[c] = int_vec;
                    5'h05: cctrl_rdata[c] = int_enable;
                    5'h06: cctrl_rdata[c] = {{(XLEN-16){1'b0}}, cctrl_load_addr};
                    5'h08: cctrl_rdata[c] = XLEN'(c);
                    5'h09: cctrl_rdata[c] = SMALL_CORE_MASK[c] ? XLEN'(2) : XLEN'(1);
                    5'h0A: cctrl_rdata[c] = SMALL_CORE_MASK[c] ? XLEN'(32'h200) : XLEN'(32'h100);
                    5'h0B: cctrl_rdata[c] = XLEN'(LOCAL_WORDS);
                    default: cctrl_rdata[c] = '0;
                endcase
            end

            // Optional standalone cold-boot BRAM pre-initialization ($readmemh)
            if (c == 0 && BOOT_HEX != "") begin : gen_boot_init
                initial $readmemh(BOOT_HEX, lram);
            end else if (c > 0 && WORKER_HEX != "") begin : gen_worker_init
                initial $readmemh(WORKER_HEX, lram);
            end

            // DMA addresses raw local words by core ID. Keep the instruction
            // port independent and arbitrate the data port even in AP reset.
            // A synchronous read replies to its original controller next cycle,
            // while another controller can already issue a different access.
            localparam int DW = N_DMA <= 1 ? 1 : $clog2(N_DMA);
            logic [DW-1:0] dma_next, dma_id;
            logic [N_DMA_A-1:0] dma_read_q, dma_take;
            logic dma_last;
            wire loader = load_we && int'(load_core) == c;
            wire lram_dhit = lram_dv && (lram_da == dmem_addr[c][LAW-1:0]);
            wire cpu_req = ram_sel && (dmem_we[c] || !lram_dhit);
            always_comb begin
                dma_take = '0;
                dma_id = '0;
                for (int i = 0; i < N_DMA; i++) begin
                    int d;
                    d = int'(dma_next) + i;
                    if (d >= N_DMA) d -= N_DMA;
                    if (!loader && !cctrl_ld_we && !(cpu_req && dma_last) &&
                        dma_take == '0 && !dma_read_q[d] && dma_sram_req[d] &&
                        dma_sram_tile[d] == 16'(c)) begin
                        dma_take[d] = 1'b1;
                        dma_id = DW'(d);
                    end
                end
            end
            wire dma_access = |dma_take;
            wire dma_write = dma_access && dma_sram_we[dma_id];
            wire dma_in_range = dma_sram_offset[dma_id] < XLEN'(LOCAL_WORDS);
            always_ff @(posedge clk or negedge rst_n) begin
                if (!rst_n) begin
                    dma_next <= '0;
                    dma_read_q <= '0;
                    dma_last <= 1'b0;
                end else begin
                    dma_last <= dma_access;
                    dma_read_q <= dma_write ? '0 : dma_take;
                    if (dma_access)
                        dma_next <= int'(dma_id)+1 >= N_DMA ? '0 : dma_id + 1'b1;
                end
            end
            assign lram_ack[c] = dma_read_q | (dma_write ? dma_take : '0);
            assign lram_reply[c] = lram_dq;

            // Use one address for both reads and writes on the data port.
            // Invalid DMA offsets must never wrap around to the boot vector.
            wire cpu_port = !loader && !cctrl_ld_we && !dma_access;
            wire [LAW-1:0] data_addr = loader ? load_addr[LAW-1:0] :
                                       cctrl_ld_we ? cctrl_load_addr[LAW-1:0] :
                                       dma_access ? dma_sram_offset[dma_id][LAW-1:0] :
                                       dmem_addr[c][LAW-1:0];
            wire [XLEN-1:0] data_in = loader ? load_wdata : cctrl_ld_we ? cctrl_wd :
                                       dma_access ? dma_sram_wdata[dma_id] : dmem_wdata[c];
            wire data_we = loader || cctrl_ld_we || (dma_write && dma_in_range) ||
                           (cpu_port && ram_sel && dmem_we[c]);
            wire lram_wr_same = data_we && (data_addr == imem_addr[c][LAW-1:0]);
            wire lram_ihit = lram_iv && (lram_ia == imem_addr[c][LAW-1:0]) && !lram_wr_same;

            always_ff @(posedge clk) begin
                if (data_we) lram[data_addr] <= data_in;
                lram_iq <= lram[imem_addr[c][LAW-1:0]];
                lram_dq <= dma_access && !dma_in_range ? '0 : lram[data_addr];
            end

            always_ff @(posedge clk or negedge core_rst_n) begin
                if (!core_rst_n) begin
                    lram_iv <= 1'b0;
                    lram_ia <= '0;
                    lram_dv <= 1'b0;
                    lram_da <= '0;
                end else begin
                    lram_iv <= i_local && !lram_wr_same;
                    lram_ia <= imem_addr[c][LAW-1:0];
                    if (cpu_port && ram_sel && !dmem_we[c]) begin
                        lram_dv <= !lram_dhit;
                        lram_da <= dmem_addr[c][LAW-1:0];
                    end else begin
                        lram_dv <= 1'b0;
                    end
                end
            end

            // Core 0 local UART hookup
            if (c == 0) begin : gen_c0_uart
                assign c0_uart_tx_v   = uart_sel &&  dmem_we[0] && (dmem_addr[0][3:0] == 4'h0);
                assign c0_uart_tx_d   = dmem_wdata[0][7:0];
                assign c0_uart_rx_req = uart_sel && !dmem_we[0] && (dmem_addr[0][3:0] == 4'h1);
            end

            // Remote window decoding
            wire d_remote = dmem_valid[c] && ((dmem_addr[c] >= WIN_SIZE) || portal_sel);
            wire i_remote = imem_valid[c] && (imem_addr[c] >= WIN_SIZE);

            /* verilator lint_off UNUSEDSIGNAL */
            wire [XLEN-1:0] r_addr = d_remote ? dmem_addr[c] : imem_addr[c];
            /* verilator lint_on UNUSEDSIGNAL */
            wire [SEL_BITS-1:0] r_win = r_addr[WIN_BITS +: SEL_BITS] - SEL_BITS'(1);

            assign rem_req[c]     = portal_sel ? portal_valid :
                                    ((d_remote || i_remote) && win_valid[c][r_win]);
            assign rem_is_dmem[c] = d_remote;
            assign rem_we[c]      = d_remote ? dmem_we[c] : 1'b0;
            assign rem_tile[c]    = portal_sel ? portal_tile : win_tile[c][r_win];
            assign rem_offset[c]  = portal_sel ? XLEN'(portal_offset) :
                                    (win_base[c][r_win] + XLEN'(r_addr[WIN_BITS-1:0]));
            assign rem_wdata[c]   = dmem_wdata[c];

            // Instruction read mux
            always_comb begin
                if (i_local) begin
                    imem_rdata[c] = lram_iq;
                    imem_ready[c] = lram_ihit;
                end else if (i_remote) begin
                    imem_rdata[c] = rem_rdata_c[c];
                    imem_ready[c] = !rem_is_dmem[c] && rem_ready_c[c];
                end else begin
                    imem_rdata[c] = '0;
                    imem_ready[c] = 1'b1;
                end
            end

            // Data read mux
            always_comb begin
                dmem_ready[c] = 1'b1;
                dmem_rdata[c] = '0;
                if (d_local) begin
                    if (mux_sel) begin
                        dmem_rdata[c] = portal_cfg_sel ? portal_cfg_rdata : mux_rdata;
                    end else if (alu_sel) begin
                        dmem_rdata[c] = alu_rdata;
                        dmem_ready[c] = alu_ready;
                    end else if (tmr_sel) begin
                        if (dmem_addr[c][3:0] == 4'h0) dmem_rdata[c] = tmr_cycles;
                        else if (dmem_addr[c][3:0] == 4'h2) begin
                            dmem_rdata[c] = tmr_cycles;
                            dmem_ready[c] = (tmr_cycles >= tmr_wake);
                        end
                    end else if (uart_sel) begin
                        if (dmem_addr[c][2:0] == 3'h1) dmem_rdata[c] = {{(XLEN-8){1'b0}}, uart_rx_data};
                        else if (dmem_addr[c][2:0] == 3'h2) dmem_rdata[c] = XLEN'(1);
                    end else if (intc_sel) begin
                        case (dmem_addr[c][2:0])
                            3'h0: dmem_rdata[c] = int_vec;
                            3'h1: dmem_rdata[c] = int_enable;
                            3'h2: dmem_rdata[c] = int_pend;
                            3'h3: dmem_rdata[c] = int_period;
                            3'h5: dmem_rdata[c] = int_saved_ip;
                            3'h7: dmem_rdata[c] = int_fault_addr;
                            default: dmem_rdata[c] = '0;
                        endcase
                    end else if (portal_sel) begin
                        dmem_rdata[c] = rem_rdata_c[c];
                        dmem_ready[c] = rem_is_dmem[c] && rem_ready_c[c];
                    end else begin
                        dmem_rdata[c] = lram_dq;
                        dmem_ready[c] = dmem_we[c] ? cpu_port : lram_dhit;
                    end
                end else if (d_remote) begin
                    dmem_rdata[c] = rem_rdata_c[c];
                    dmem_ready[c] = rem_is_dmem[c] && rem_ready_c[c];
                end
            end
        end
    endgenerate

    // ------------------------------------------------------------------------
    // Parallel Per-Tile Crossbar Arbiters (multiple tiles serve cores in parallel!)
    // ------------------------------------------------------------------------
    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) rr_ptr <= '0;
        else if (int'(rr_ptr) + 1 >= N_MASTERS) rr_ptr <= '0;
        else        rr_ptr <= rr_ptr + 1'b1;
    end

    // SRAM reads need two consecutive cycles. Advance priority on a
    // completed word, keeping the same requester first until it is ready.
    logic [CIDW-1:0] sram_next;
    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) sram_next <= '0;
        else if (sram_gnt_v) begin
            if (!sram_ready) sram_next <= sram_gnt_id;
            else if (int'(sram_gnt_id) + 1 >= N_MASTERS) sram_next <= '0;
            else sram_next <= sram_gnt_id + 1'b1;
        end
    end
    always_comb begin
        sram_gnt_v = 1'b0;
        sram_gnt_id = '0;
        for (int i = 0; i < N_MASTERS; i++) begin
            int idx;
            idx = int'(sram_next) + i;
            if (idx >= N_MASTERS) idx -= N_MASTERS;
            if (!sram_gnt_v && rem_req[idx] && rem_tile[idx] == 12'h100) begin
                sram_gnt_v = 1'b1;
                sram_gnt_id = CIDW'(idx);
            end
        end
    end

    // Per-tile round-robin arbitration helper
    always_comb begin
        int idx_i;
        logic [CIDW-1:0] idx;
        shuart_gnt_v = 1'b0; shuart_gnt_id = '0;
        sd_gnt_v     = 1'b0; sd_gnt_id     = '0;
        fb_gnt_v     = 1'b0; fb_gnt_id     = '0;
        ps2_gnt_v    = 1'b0; ps2_gnt_id    = '0;
        eth_gnt_v    = 1'b0; eth_gnt_id    = '0;
        sys_gnt_v    = 1'b0; sys_gnt_id    = '0;
        for (int m0 = 0; m0 < N_MB_A; m0++)  begin mb_gnt_v[m0]   = 1'b0; mb_gnt_id[m0]   = '0; end
        for (int dm0 = 0; dm0 < N_DMA_A; dm0++) begin dma_gnt_v[dm0] = 1'b0; dma_gnt_id[dm0] = '0; end
        for (int d0 = 0; d0 < N_DIV_A; d0++) begin div_gnt_v[d0]  = 1'b0; div_gnt_id[d0]  = '0; end
        for (int f0 = 0; f0 < N_FPU_A; f0++) begin fpu_gnt_v[f0]  = 1'b0; fpu_gnt_id[f0]  = '0; end
        for (int a0 = 0; a0 < N_XA_A; a0++)  begin xalu_gnt_v[a0] = 1'b0; xalu_gnt_id[a0] = '0; end
        for (int b0 = 0; b0 < N_BO_A; b0++)  begin bitop_gnt_v[b0] = 1'b0; bitop_gnt_id[b0] = '0; end
        for (int r0 = 0; r0 < N_RNG_A; r0++) begin rng_gnt_v[r0] = 1'b0; rng_gnt_id[r0] = '0; end
        for (int q0 = 0; q0 < N_FM_A; q0++) begin fm_gnt_v[q0] = 1'b0; fm_gnt_id[q0] = '0; end
        for (int i = 0; i < N_MASTERS; i++) begin
            idx_i = int'(rr_ptr) + i;
            if (idx_i >= N_MASTERS) idx_i = idx_i - N_MASTERS;
            idx = CIDW'(idx_i);
            if (rem_req[idx]) begin
                if (!shuart_gnt_v && rem_tile[idx] == 12'h300) begin shuart_gnt_v = 1'b1; shuart_gnt_id = idx; end
                if (!sd_gnt_v     && rem_tile[idx] == 12'h400) begin sd_gnt_v     = 1'b1; sd_gnt_id     = idx; end
                for (int dm1 = 0; dm1 < N_DMA; dm1++) begin
                    if (!dma_gnt_v[dm1] && rem_tile[idx] == 12'(12'h500 + dm1)) begin
                        dma_gnt_v[dm1]  = 1'b1;
                        dma_gnt_id[dm1] = idx;
                    end
                end
                if (!fb_gnt_v     && rem_tile[idx] == 12'h800) begin fb_gnt_v     = 1'b1; fb_gnt_id     = idx; end
                if (!ps2_gnt_v    && rem_tile[idx] == 12'h900) begin ps2_gnt_v    = 1'b1; ps2_gnt_id    = idx; end
                if (!eth_gnt_v    && rem_tile[idx] == 12'hC00) begin eth_gnt_v    = 1'b1; eth_gnt_id    = idx; end
                if (!sys_gnt_v    && rem_tile[idx] == 12'h380) begin sys_gnt_v    = 1'b1; sys_gnt_id    = idx; end
                for (int m1 = 0; m1 < N_MBOX; m1++) begin
                    if (!mb_gnt_v[m1] && rem_tile[idx] == 12'(12'h200 + m1)) begin
                        mb_gnt_v[m1]  = 1'b1;
                        mb_gnt_id[m1] = idx;
                    end
                end
                for (int d1 = 0; d1 < N_DIV; d1++) begin
                    if (!div_gnt_v[d1] && rem_tile[idx] == 12'(12'h600 + d1)) begin
                        div_gnt_v[d1]  = 1'b1;
                        div_gnt_id[d1] = idx;
                    end
                end
                for (int f1 = 0; f1 < N_FPU; f1++) begin
                    if (!fpu_gnt_v[f1] && rem_tile[idx] == 12'(12'h700 + f1)) begin
                        fpu_gnt_v[f1]  = 1'b1;
                        fpu_gnt_id[f1] = idx;
                    end
                end
                for (int a1 = 0; a1 < N_XALU; a1++) begin
                    if (!xalu_gnt_v[a1] && rem_tile[idx] == 12'(12'hA00 + a1)) begin
                        xalu_gnt_v[a1]  = 1'b1;
                        xalu_gnt_id[a1] = idx;
                    end
                end
                for (int b1 = 0; b1 < N_BITOP; b1++) begin
                    if (!bitop_gnt_v[b1] && rem_tile[idx] == 12'(12'hD00 + b1)) begin
                        bitop_gnt_v[b1]  = 1'b1;
                        bitop_gnt_id[b1] = idx;
                    end
                end
                for (int r1 = 0; r1 < N_RNG; r1++) begin
                    if (!rng_gnt_v[r1] && rem_tile[idx] == 12'(12'hD40 + r1)) begin
                        rng_gnt_v[r1]  = 1'b1;
                        rng_gnt_id[r1] = idx;
                    end
                end
                for (int q1 = 0; q1 < N_FIELDMUL; q1++) begin
                    if (!fm_gnt_v[q1] && rem_tile[idx] == 12'(12'hD50 + q1)) begin
                        fm_gnt_v[q1] = 1'b1;
                        fm_gnt_id[q1] = idx;
                    end
                end
            end
        end
    end

    // Shared SRAM (Tile 0x100)
    wire sram_req     = sram_gnt_v;
    logic [XLEN-1:0] sram_rdata;
    logic            sram_ready;

    generate
        for (genvar dm = 0; dm < N_DMA; dm++) begin : gen_dma
            localparam int DM_MID = DMA_MID_BASE + dm;
            assign rem_req[DM_MID]    = dma_sram_req[dm];
            assign rem_we[DM_MID]     = dma_sram_we[dm];
            assign rem_tile[DM_MID]   = dma_sram_tile[dm][11:0];
            assign rem_offset[DM_MID] = dma_sram_offset[dm];
            assign rem_wdata[DM_MID]  = dma_sram_wdata[dm];

            mayn_dma #(.XLEN(XLEN)) u_dma (
                .clk         (clk),
                .rst_n       (rst_n),
                .reg_req     (dma_gnt_v[dm]),
                .reg_we      (rem_we[dma_gnt_id[dm]]),
                .reg_offset  (rem_offset[dma_gnt_id[dm]][2:0]),
                .reg_wdata   (rem_wdata[dma_gnt_id[dm]]),
                .reg_rdata   (dma_reg_rdata[dm]),
                .reg_ready   (dma_reg_ready[dm]),
                .sram_req    (dma_sram_req[dm]),
                .sram_we     (dma_sram_we[dm]),
                .sram_tile   (dma_sram_tile[dm]),
                .sram_offset (dma_sram_offset[dm]),
                .sram_wdata  (dma_sram_wdata[dm]),
                .sram_rdata  (rem_rdata_c[DM_MID]),
                .sram_ready  (rem_ready_c[DM_MID]),
                .sram_grant  (rem_ready_c[DM_MID])
            );
        end
        if (N_DMA == 0) begin : gen_no_dma
            assign dma_reg_rdata[0]   = '0;
            assign dma_reg_ready[0]   = 1'b1;
            assign dma_sram_req[0]    = 1'b0;
            assign dma_sram_we[0]     = 1'b0;
            assign dma_sram_tile[0]   = 16'h0100;
            assign dma_sram_offset[0] = '0;
            assign dma_sram_wdata[0]  = '0;
        end
    endgenerate

    mayn_sram #(.XLEN(XLEN), .WORDS(SHRAM_WORDS)) u_shram (
        .clk    (clk),
        .rst_n  (rst_n),
        .req    (sram_req),
        .we     (rem_we[sram_gnt_id]),
        .offset (rem_offset[sram_gnt_id]),
        .wdata  (rem_wdata[sram_gnt_id]),
        .rdata  (sram_rdata),
        .ready  (sram_ready)
    );

    // Mailboxes (Tiles 0x200 .. 0x200 + N_MBOX - 1)
    logic [XLEN-1:0]  mb_rdata [0:N_MB_A-1];
    logic [N_MB_A-1:0] mb_ready;

    genvar m;
    generate
        if (N_MBOX == 0) begin : gen_no_mb
            assign mb_rdata[0] = '0;
            assign mb_ready[0] = 1'b1;
        end
        for (m = 0; m < N_MBOX; m++) begin : gen_mb
            mayn_mbox #(.XLEN(XLEN), .DEPTH(64)) u_mb (
                .clk    (clk),
                .rst_n  (rst_n),
                .req    (mb_gnt_v[m]),
                .we     (rem_we[mb_gnt_id[m]]),
                .offset (rem_offset[mb_gnt_id[m]][1:0]),
                .wdata  (rem_wdata[mb_gnt_id[m]]),
                .rdata  (mb_rdata[m]),
                .ready  (mb_ready[m])
            );
        end
    endgenerate

    // Hardware Dividers (Tiles 0x600..), IEEE-754 FPUs (Tiles 0x700..), Extra Shared ALUs (Tiles 0xA00..)
    logic [XLEN-1:0]   div_rdata  [0:N_DIV_A-1];
    logic [N_DIV_A-1:0] div_ready;
    logic [XLEN-1:0]   fpu_rdata  [0:N_FPU_A-1];
    logic [N_FPU_A-1:0] fpu_ready;
    logic [XLEN-1:0]   xalu_rdata [0:N_XA_A-1];

    genvar d, f, a;
    generate
        if (N_DIV == 0) begin : gen_no_div
            assign div_rdata[0] = '0;
            assign div_ready[0] = 1'b1;
        end
        for (d = 0; d < N_DIV; d++) begin : gen_div
            mayn_div #(.XLEN(XLEN)) u_div (
                .clk    (clk),
                .rst_n  (rst_n),
                .req    (div_gnt_v[d]),
                .we     (rem_we[div_gnt_id[d]]),
                .offset (rem_offset[div_gnt_id[d]][3:0]),
                .wdata  (rem_wdata[div_gnt_id[d]]),
                .rdata  (div_rdata[d]),
                .ready  (div_ready[d])
            );
        end

        if (N_FPU == 0) begin : gen_no_fpu
            assign fpu_rdata[0] = '0;
            assign fpu_ready[0] = 1'b1;
        end
        for (f = 0; f < N_FPU; f++) begin : gen_fpu
            if (FPU_HALF_CLK) begin : gen_fpu_cdc
                logic            fpu_clk_div;
                logic            f_req, f_we, f_rdy;
                logic [3:0]      f_off;
                logic [XLEN-1:0] f_wd, f_rd;
                always_ff @(posedge clk or negedge rst_n) begin
                    if (!rst_n) fpu_clk_div <= 1'b0;
                    else        fpu_clk_div <= ~fpu_clk_div;
                end
                mayn_cdc_tile #(.XLEN(XLEN), .OFF_W(4)) u_fpu_cdc (
                    .sys_clk     (clk),
                    .sys_rst_n   (rst_n),
                    .sys_req     (fpu_gnt_v[f]),
                    .sys_we      (rem_we[fpu_gnt_id[f]]),
                    .sys_offset  (rem_offset[fpu_gnt_id[f]][3:0]),
                    .sys_wdata   (rem_wdata[fpu_gnt_id[f]]),
                    .sys_rdata   (fpu_rdata[f]),
                    .sys_ready   (fpu_ready[f]),
                    .tile_clk    (fpu_clk_div),
                    .tile_rst_n  (rst_n),
                    .tile_req    (f_req),
                    .tile_we     (f_we),
                    .tile_offset (f_off),
                    .tile_wdata  (f_wd),
                    .tile_rdata  (f_rd),
                    .tile_ready  (f_rdy)
                );
                mayn_fpu #(.XLEN(XLEN)) u_fpu (
                    .clk    (fpu_clk_div),
                    .rst_n  (rst_n),
                    .req    (f_req),
                    .we     (f_we),
                    .offset (f_off),
                    .wdata  (f_wd[31:0]),
                    .rdata  (f_rd),
                    .ready  (f_rdy)
                );
            end else begin : gen_fpu_sync
                mayn_fpu #(.XLEN(XLEN)) u_fpu (
                    .clk    (clk),
                    .rst_n  (rst_n),
                    .req    (fpu_gnt_v[f]),
                    .we     (rem_we[fpu_gnt_id[f]]),
                    .offset (rem_offset[fpu_gnt_id[f]][3:0]),
                    .wdata  (rem_wdata[fpu_gnt_id[f]][31:0]),
                    .rdata  (fpu_rdata[f]),
                    .ready  (fpu_ready[f])
                );
            end
        end

        if (N_XALU == 0) begin : gen_no_xalu
            assign xalu_rdata[0] = '0;
        end
        for (a = 0; a < N_XALU; a++) begin : gen_xalu
            logic xalu_rdy_unused;
            mayn_alu #(.XLEN(XLEN), .HAS_MUL(1'b1), .PIPE_MUL(1'b0)) u_xalu (
                .clk    (clk),
                .rst_n  (rst_n),
                .we     (xalu_gnt_v[a] && rem_we[xalu_gnt_id[a]]),
                .offset (rem_offset[xalu_gnt_id[a]][3:0]),
                .wdata  (rem_wdata[xalu_gnt_id[a]]),
                .rdata  (xalu_rdata[a]),
                .ready  (xalu_rdy_unused)
            );
        end
    endgenerate

    // Extra Remote ALUs (Tiles 0xA00..0xA07) & BitOp/Crypto Tiles (0xD00..0xD07)
    logic [XLEN-1:0] bitop_rdata [0:N_BO_A-1];
    logic [N_BO_A-1:0] bitop_ready;
    logic [XLEN-1:0] rng_rdata [0:N_RNG_A-1];
    logic [N_RNG_A-1:0] rng_ready;
    logic [XLEN-1:0] fieldmul_rdata [0:N_FM_A-1];
    logic [N_FM_A-1:0] fieldmul_ready;

    // PC Peripherals: MicroSD SPI (Tile 0x400), Display FB (Tile 0x800), PS/2 HID (Tile 0x900)
    logic [XLEN-1:0] sd_rdata, fb_rdata, ps2_rdata, eth_rdata;
    logic            sd_ready, fb_ready, ps2_ready, eth_ready;

    generate
        if (SIM_BLK) begin : gen_sim_blk
            /* verilator lint_off UNUSEDSIGNAL */
            wire _unused_sd_miso = sd_miso;
            /* verilator lint_on UNUSEDSIGNAL */
            assign blk_req    = sd_gnt_v;
            assign blk_we     = rem_we[sd_gnt_id];
            assign blk_offset = rem_offset[sd_gnt_id][9:0];
            assign blk_wdata  = rem_wdata[sd_gnt_id];
            assign sd_rdata   = blk_rdata;
            assign sd_ready   = 1'b1;
            assign sd_sclk    = 1'b0;
            assign sd_mosi    = 1'b1;
            assign sd_cs_n    = 1'b1;
        end else if (HAS_SD) begin : gen_sd
            /* verilator lint_off UNUSEDSIGNAL */
            wire _unused_blk_rdata = &{1'b0, blk_rdata};
            /* verilator lint_on UNUSEDSIGNAL */
            assign blk_req    = 1'b0;
            assign blk_we     = 1'b0;
            assign blk_offset = '0;
            assign blk_wdata  = '0;
            mayn_spi_sd #(.XLEN(XLEN)) u_sd (
                .clk     (clk),
                .rst_n   (rst_n),
                .req     (sd_gnt_v),
                .we      (rem_we[sd_gnt_id]),
                .offset  (rem_offset[sd_gnt_id][9:0]),
                .wdata   (rem_wdata[sd_gnt_id]),
                .rdata   (sd_rdata),
                .ready   (sd_ready),
                .sd_sclk (sd_sclk),
                .sd_mosi (sd_mosi),
                .sd_miso (sd_miso),
                .sd_cs_n (sd_cs_n)
            );
        end else begin : gen_no_sd
            /* verilator lint_off UNUSEDSIGNAL */
            wire _unused_blk_rdata = &{1'b0, blk_rdata};
            /* verilator lint_on UNUSEDSIGNAL */
            assign blk_req    = 1'b0;
            assign blk_we     = 1'b0;
            assign blk_offset = '0;
            assign blk_wdata  = '0;
            assign sd_rdata = '0;
            assign sd_ready = 1'b1;
            assign sd_sclk  = 1'b0;
            assign sd_mosi  = 1'b1;
            assign sd_cs_n  = 1'b1;
        end

        if (HAS_FB) begin : gen_fb
            mayn_fb #(.XLEN(XLEN), .COLOR_BITS(FB_COLOR_BITS)) u_fb (
                .clk       (clk),
                .rst_n     (rst_n),
                .req       (fb_gnt_v),
                .we        (rem_we[fb_gnt_id]),
                .offset    (rem_offset[fb_gnt_id][15:0]),
                .wdata     (rem_wdata[fb_gnt_id]),
                .rdata     (fb_rdata),
                .ready     (fb_ready),
                .pix_clk   (pix_clk),
                .vid_hsync (vid_hsync),
                .vid_vsync (vid_vsync),
                .vid_de    (vid_de),
                .vid_r     (vid_r),
                .vid_g     (vid_g),
                .vid_b     (vid_b)
            );
        end else begin : gen_no_fb
            assign fb_rdata  = '0;
            assign fb_ready  = 1'b1;
            assign vid_hsync = 1'b1;
            assign vid_vsync = 1'b1;
            assign vid_de    = 1'b0;
            assign vid_r     = 8'd0;
            assign vid_g     = 8'd0;
            assign vid_b     = 8'd0;
        end

        if (HAS_PS2) begin : gen_ps2
            mayn_ps2 #(.XLEN(XLEN), .DEPTH(64)) u_ps2 (
                .clk      (clk),
                .rst_n    (rst_n),
                .req      (ps2_gnt_v),
                .we       (rem_we[ps2_gnt_id]),
                .offset   (rem_offset[ps2_gnt_id][2:0]),
                .wdata    (rem_wdata[ps2_gnt_id]),
                .rdata    (ps2_rdata),
                .ready    (ps2_ready),
                .ps2_clk  (ps2_clk),
                .ps2_data (ps2_data)
            );
        end else begin : gen_no_ps2
            assign ps2_rdata = '0;
            assign ps2_ready = 1'b1;
        end

        if (HAS_ETH) begin : gen_eth
            mayn_eth #(.XLEN(XLEN)) u_eth (
                .clk    (clk),
                .rst_n  (rst_n),
                .req    (eth_gnt_v),
                .we     (rem_we[eth_gnt_id]),
                .offset (rem_offset[eth_gnt_id][10:0]),
                .wdata  (rem_wdata[eth_gnt_id]),
                .rdata  (eth_rdata),
                .ready  (eth_ready)
            );
        end else begin : gen_no_eth
            assign eth_rdata = '0;
            assign eth_ready = 1'b1;
        end

        if (N_BITOP == 0) begin : gen_no_bitop
            assign bitop_rdata[0] = '0;
            assign bitop_ready[0] = 1'b1;
        end
        for (genvar bo = 0; bo < N_BITOP; bo++) begin : gen_bitop
            mayn_bitop #(.XLEN(XLEN)) u_bitop (
                .clk    (clk),
                .rst_n  (rst_n),
                .req    (bitop_gnt_v[bo]),
                .we     (rem_we[bitop_gnt_id[bo]]),
                .offset (rem_offset[bitop_gnt_id[bo]][4:0]),
                .wdata  (rem_wdata[bitop_gnt_id[bo]]),
                .rdata  (bitop_rdata[bo]),
                .ready  (bitop_ready[bo])
            );
        end
        
        if (N_RNG == 0) begin : gen_no_rng
            assign rng_rdata[0] = '0;
            assign rng_ready[0] = 1'b1;
        end
        for (genvar r = 0; r < N_RNG; r++) begin : gen_rng
            mayn_rng #(.XLEN(XLEN)) u_rng (
                .clk    (clk),
                .rst_n  (rst_n),
                .req    (rng_gnt_v[r]),
                .we     (rem_we[rng_gnt_id[r]]),
                .offset (rem_offset[rng_gnt_id[r]][4:0]),
                .wdata  (rem_wdata[rng_gnt_id[r]]),
                .rdata  (rng_rdata[r]),
                .ready  (rng_ready[r])
            );
        end

        if (N_FIELDMUL == 0) begin : gen_no_fieldmul
            assign fieldmul_rdata[0] = '0;
            assign fieldmul_ready[0] = 1'b1;
        end
        for (genvar fm = 0; fm < N_FIELDMUL; fm++) begin : gen_fieldmul
            mayn_fieldmul #(.XLEN(XLEN)) u_fieldmul (
                .clk(clk), .rst_n(rst_n), .req(fm_gnt_v[fm]),
                .we(rem_we[fm_gnt_id[fm]]),
                .offset(rem_offset[fm_gnt_id[fm]][2:0]),
                .wdata(rem_wdata[fm_gnt_id[fm]]),
                .rdata(fieldmul_rdata[fm]), .ready(fieldmul_ready[fm])
            );
        end
    endgenerate

    // Shared UART (Tile 0x300)
    wire sh_uart_tx_v = shuart_gnt_v && rem_we[shuart_gnt_id] && (rem_offset[shuart_gnt_id][1:0] == 2'h0);

    assign uart_tx_valid = c0_uart_tx_v || sh_uart_tx_v;
    assign uart_tx_data  = c0_uart_tx_v ? c0_uart_tx_d : rem_wdata[shuart_gnt_id][7:0];
    assign uart_rx_req   = c0_uart_rx_req;

    // Shared System Control (Tile 0x380). Resource descriptors are constants
    // selected directly by address, so discovery has no selector races.
    localparam int RESOURCE_COUNT = N_CORES + 2 + N_MBOX + (HAS_SD ? 1 : 0) +
                                    N_DMA + N_DIV + N_FPU +
                                    (HAS_FB ? 1 : 0) + (HAS_PS2 ? 1 : 0) + N_XALU +
                                    (HAS_ETH ? 1 : 0) + N_BITOP + N_RNG + N_FIELDMUL;
    logic [XLEN-1:0] sys_rdata;
    always_comb begin
        int ri, rf, cursor;
        logic [15:0] rclass, rinst, rtile;
        logic [31:0] rcaps, rpolicy;
        logic [XLEN-1:0] rcapacity;
        sys_rdata = '0;
        ri = (int'(sys_offset) - 4096) >> 3;
        rf = int'(sys_offset[2:0]);
        cursor = 0;
        rclass = '0; rinst = '0; rtile = '0; rcaps = '0; rpolicy = '0; rcapacity = '0;

        if (ri >= cursor && ri < cursor + N_CORES) begin
            rclass = 16'h0001; rinst = 16'(ri - cursor); rtile = 16'h0380;
            rcaps = SMALL_CORE_MASK[ri-cursor] ? 32'h0000_0200 : 32'h0000_0100;
            rpolicy = 32'h1; rcapacity = XLEN'(LOCAL_WORDS);
        end
        cursor += N_CORES;
        if (ri == cursor) begin rclass = 16'h0002; rtile = 16'h0100; rpolicy = 32'h2; rcapacity = XLEN'(SHRAM_WORDS); end
        cursor += 1;
        if (ri >= cursor && ri < cursor + N_MBOX) begin rclass = 16'h0003; rinst = 16'(ri-cursor); rtile = 16'(512 + ri-cursor); rcaps = 32'h4; rpolicy = 32'h1; rcapacity = XLEN'(64); end
        cursor += N_MBOX;
        if (ri == cursor) begin rclass = 16'h0004; rtile = 16'h0300; rpolicy = 32'h4; end
        cursor += 1;
        if (HAS_SD) begin
            if (ri == cursor) begin rclass = 16'h0005; rtile = 16'h0400; rcaps = 32'h1; rpolicy = 32'h1; rcapacity = XLEN'(512); end
            cursor += 1;
        end
        if (ri >= cursor && ri < cursor + N_DMA) begin rclass = 16'h0006; rinst = 16'(ri-cursor); rtile = 16'(1280 + ri-cursor); rcaps = 32'h7; rpolicy = 32'h1; end
        cursor += N_DMA;
        if (ri >= cursor && ri < cursor + N_DIV) begin rclass = 16'h0007; rinst = 16'(ri-cursor); rtile = 16'(1536 + ri-cursor); rcaps = 32'h1; rpolicy = 32'h1; end
        cursor += N_DIV;
        if (ri >= cursor && ri < cursor + N_FPU) begin rclass = 16'h0008; rinst = 16'(ri-cursor); rtile = 16'(1792 + ri-cursor); rcaps = 32'h1; rpolicy = 32'h1; end
        cursor += N_FPU;
        if (HAS_FB) begin
            if (ri == cursor) begin rclass = 16'h0009; rtile = 16'h0800; rpolicy = 32'h4; rcapacity = XLEN'(256 | (192 << 16)); end
            cursor += 1;
        end
        if (HAS_PS2) begin
            if (ri == cursor) begin rclass = 16'h000A; rtile = 16'h0900; rcaps = 32'h4; rpolicy = 32'h4; end
            cursor += 1;
        end
        if (ri >= cursor && ri < cursor + N_XALU) begin rclass = 16'h000B; rinst = 16'(ri-cursor); rtile = 16'(2560 + ri-cursor); rcaps = 32'h1; rpolicy = 32'h1; end
        cursor += N_XALU;
        if (HAS_ETH) begin
            if (ri == cursor) begin rclass = 16'h000C; rtile = 16'h0C00; rcaps = 32'h4; rpolicy = 32'h4; rcapacity = XLEN'(1536); end
            cursor += 1;
        end
        if (ri >= cursor && ri < cursor + N_BITOP) begin rclass = 16'h000D; rinst = 16'(ri-cursor); rtile = 16'(3328 + ri-cursor); rcaps = (XLEN == 64) ? 32'h1F : 32'h0F; rpolicy = 32'h1; end
        cursor += N_BITOP;
        if (ri >= cursor && ri < cursor + N_RNG) begin rclass = 16'h000E; rinst = 16'(ri-cursor); rtile = 16'(3392 + ri-cursor); rcaps = 32'h1; rpolicy = 32'h4; rcapacity = XLEN'(32); end
        cursor += N_RNG;
        if (ri >= cursor && ri < cursor + N_FIELDMUL) begin rclass = 16'h000F; rinst = 16'(ri-cursor); rtile = 16'(3408 + ri-cursor); rcaps = 32'h3; rpolicy = 32'h1; end
        cursor += N_FIELDMUL;

        if (sys_offset < 16'h0100) begin
            case (sys_offset)
                16'h0000: sys_rdata = XLEN'(32'h4D535953); // "MSYS"
                16'h0001: sys_rdata = XLEN'(1);
                16'h0002: sys_rdata = XLEN'(N_CORES);
                16'h0003: sys_rdata = XLEN'(RESOURCE_COUNT);
                16'h0004: sys_rdata = XLEN'(8);
                16'h0005: sys_rdata = WIN_SIZE;
                16'h0006: sys_rdata = XLEN'(SHRAM_WORDS);
                16'h0007: sys_rdata = XLEN'(8);  // compact portal count
                16'h0008: sys_rdata = XLEN'(32); // words per portal
                default: sys_rdata = '0;
            endcase
        end else if (sys_core_sel && int'(sys_core_num) < N_CORES) begin
            sys_rdata = cctrl_rdata[int'(sys_core_num)];
        end else if (sys_offset >= 16'h1000 && ri < RESOURCE_COUNT) begin
            case (rf)
                0: sys_rdata = XLEN'(rclass);
                1: sys_rdata = XLEN'(rinst);
                2: sys_rdata = XLEN'(rtile);
                3: sys_rdata = XLEN'(rcaps);
                4: sys_rdata = rcapacity;
                5: sys_rdata = XLEN'(rpolicy);
                default: sys_rdata = '0;
            endcase
        end
    end

    // Per-master crossbar response mux (cores + DMA masters)
    always_comb begin
        for (int c2 = 0; c2 < N_MASTERS; c2++) begin
            rem_rdata_c[c2] = '0;
            rem_ready_c[c2] = 1'b0;
            if (sram_gnt_v && (int'(sram_gnt_id) == c2)) begin
                rem_rdata_c[c2] = sram_rdata;
                rem_ready_c[c2] = sram_ready;
            end else if (sd_gnt_v && (int'(sd_gnt_id) == c2)) begin
                rem_rdata_c[c2] = sd_rdata;
                rem_ready_c[c2] = sd_ready;
            end else if (fb_gnt_v && (int'(fb_gnt_id) == c2)) begin
                rem_rdata_c[c2] = fb_rdata;
                rem_ready_c[c2] = fb_ready;
            end else if (ps2_gnt_v && (int'(ps2_gnt_id) == c2)) begin
                rem_rdata_c[c2] = ps2_rdata;
                rem_ready_c[c2] = ps2_ready;
            end else if (eth_gnt_v && (int'(eth_gnt_id) == c2)) begin
                rem_rdata_c[c2] = eth_rdata;
                rem_ready_c[c2] = eth_ready;
            end else if (shuart_gnt_v && (int'(shuart_gnt_id) == c2)) begin
                rem_rdata_c[c2] = '0;
                rem_ready_c[c2] = 1'b1;
            end else if (sys_gnt_v && (int'(sys_gnt_id) == c2)) begin
                rem_rdata_c[c2] = sys_rdata;
                rem_ready_c[c2] = 1'b1;
            end else begin
                for (int lc = 0; lc < N_CORES; lc++) begin
                    if (c2 >= DMA_MID_BASE && lram_ack[lc][c2-DMA_MID_BASE]) begin
                        rem_rdata_c[c2] = lram_reply[lc];
                        rem_ready_c[c2] = 1'b1;
                    end
                end
                for (int dm2 = 0; dm2 < N_DMA; dm2++) begin
                    if (dma_gnt_v[dm2] && (int'(dma_gnt_id[dm2]) == c2)) begin
                        rem_rdata_c[c2] = dma_reg_rdata[dm2];
                        rem_ready_c[c2] = dma_reg_ready[dm2];
                    end
                end
                for (int m2 = 0; m2 < N_MBOX; m2++) begin
                    if (mb_gnt_v[m2] && (int'(mb_gnt_id[m2]) == c2)) begin
                        rem_rdata_c[c2] = mb_rdata[m2];
                        rem_ready_c[c2] = mb_ready[m2];
                    end
                end
                for (int d2 = 0; d2 < N_DIV; d2++) begin
                    if (div_gnt_v[d2] && (int'(div_gnt_id[d2]) == c2)) begin
                        rem_rdata_c[c2] = div_rdata[d2];
                        rem_ready_c[c2] = div_ready[d2];
                    end
                end
                for (int f2 = 0; f2 < N_FPU; f2++) begin
                    if (fpu_gnt_v[f2] && (int'(fpu_gnt_id[f2]) == c2)) begin
                        rem_rdata_c[c2] = fpu_rdata[f2];
                        rem_ready_c[c2] = fpu_ready[f2];
                    end
                end
                for (int a2 = 0; a2 < N_XALU; a2++) begin
                    if (xalu_gnt_v[a2] && (int'(xalu_gnt_id[a2]) == c2)) begin
                        rem_rdata_c[c2] = xalu_rdata[a2];
                        rem_ready_c[c2] = 1'b1;
                    end
                end
                for (int b2 = 0; b2 < N_BITOP; b2++) begin
                    if (bitop_gnt_v[b2] && (int'(bitop_gnt_id[b2]) == c2)) begin
                        rem_rdata_c[c2] = bitop_rdata[b2];
                        rem_ready_c[c2] = bitop_ready[b2];
                    end
                end
                for (int r2 = 0; r2 < N_RNG; r2++) begin
                    if (rng_gnt_v[r2] && (int'(rng_gnt_id[r2]) == c2)) begin
                        rem_rdata_c[c2] = rng_rdata[r2];
                        rem_ready_c[c2] = rng_ready[r2];
                    end
                end
                for (int q2 = 0; q2 < N_FIELDMUL; q2++) begin
                    if (fm_gnt_v[q2] && (int'(fm_gnt_id[q2]) == c2)) begin
                        rem_rdata_c[c2] = fieldmul_rdata[q2];
                        rem_ready_c[c2] = fieldmul_ready[q2];
                    end
                end
            end
        end
    end
endmodule
