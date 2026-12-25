// Synthesizable Multi-Core Pipelined MAYN SoC (XLEN = 32 or 64, N_CORES = 4)
// Features:
//   - N_CORES pipelined mayn_core tiles, each with local dual-port SRAM, ALU, Muxer, Timer
//   - Round-robin remote arbiter supporting BOTH data and instruction fetches to Shared SRAM
//   - Shared SRAM (tile 0x100) with atomic test-and-set LOCK at offset 65535
//   - 4 Inter-core FIFO Mailboxes (tiles 0x200..0x203)
//   - Local UART on Core 0 (0x30..0x3F) + Shared UART (tile 0x300)

module mayn_mp_soc #(
    parameter int XLEN        = 32,
    parameter int N_CORES     = 4,
    parameter int N_MBOX      = 4,
    parameter int LOCAL_WORDS = 65536,
    parameter int SHRAM_WORDS = 65535
) (
    input  logic            clk,
    input  logic            rst_n,
    output logic            all_halted,

    // External UART interface (Core 0 local + Shared UART tile 0x300)
    output logic            uart_tx_valid,
    output logic [7:0]      uart_tx_data,
    output logic            uart_rx_req,
    input  logic [7:0]      uart_rx_data,

    // External per-core RAM loader port (active while !rst_n)
    input  logic            load_we,
    input  logic [3:0]      load_core,
    input  logic [15:0]     load_addr,
    input  logic [XLEN-1:0] load_wdata
);
    localparam logic [XLEN-1:0] WIN_SIZE = XLEN'(32'h10000);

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

    logic [7:0][11:0]     win_tile  [0:N_CORES-1];
    logic [7:0][15:0]     win_base  [0:N_CORES-1];
    logic [7:0]           win_valid [0:N_CORES-1];

    // Remote arbiter request per core (prioritizes dmem over imem within a core)
    logic [N_CORES-1:0] rem_req;
    logic               rem_is_dmem [0:N_CORES-1];
    logic               rem_we      [0:N_CORES-1];
    logic [11:0]        rem_tile    [0:N_CORES-1];
    logic [15:0]        rem_offset  [0:N_CORES-1];
    logic [XLEN-1:0]    rem_wdata   [0:N_CORES-1];

    // Per-tile parallel crossbar grant signals (eliminates single-bus contention!)
    localparam int CIDW = $clog2(N_CORES);
    logic [CIDW-1:0] rr_ptr;

    logic            sram_gnt_v, dma_gnt_v, div_gnt_v, fpu_gnt_v, shuart_gnt_v;
    logic [CIDW-1:0] sram_gnt_id, dma_gnt_id, div_gnt_id, fpu_gnt_id, shuart_gnt_id;
    logic [N_MBOX-1:0] mb_gnt_v;
    logic [CIDW-1:0]   mb_gnt_id [0:N_MBOX-1];

    logic [XLEN-1:0] rem_rdata_c [0:N_CORES-1];
    logic            rem_ready_c [0:N_CORES-1];

    // Core 0 local UART signals
    logic       c0_uart_tx_v, c0_uart_rx_req;
    logic [7:0] c0_uart_tx_d;

    // Instantiate N_CORES tiles
    genvar c;
    generate
        for (c = 0; c < N_CORES; c++) begin : gen_core
            logic [6:0][XLEN-1:0] dbg_unused;

            // Per-core Interrupt Controller (0x0038..0x003F)
            logic [XLEN-1:0] int_vec, int_enable, int_pend, int_period, int_cnt, int_saved_ip;
            logic            int_in_irq, core_irq_ack;
            logic [XLEN-1:0] core_irq_saved_ip;
            wire             core_irq_req  = !int_in_irq && (int_vec != '0) && ((int_pend & int_enable) != '0);
            logic            core_reti_req;

            mayn_core #(.XLEN(XLEN)) u_core (
                .clk          (clk),
                .rst_n        (rst_n),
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
            assign core_reti_req = intc_sel && dmem_we[c] && (dmem_addr[c][2:0] == 3'h6) && (dmem_wdata[c] != '0);
            wire ram_sel  = d_local && !mux_sel && !alu_sel && !tmr_sel && !uart_sel && !intc_sel;

            logic [XLEN-1:0] mux_rdata, alu_rdata;

            mayn_muxer #(
                .XLEN       (XLEN),
                .CORE_ID    (c),
                .CORE_COUNT (N_CORES)
            ) u_mux (
                .clk       (clk),
                .rst_n     (rst_n),
                .we        (mux_sel && dmem_we[c]),
                .offset    (dmem_addr[c][2:0]),
                .wdata     (dmem_wdata[c][15:0]),
                .rdata     (mux_rdata),
                .win_tile  (win_tile[c]),
                .win_base  (win_base[c]),
                .win_valid (win_valid[c])
            );

            mayn_alu #(.XLEN(XLEN)) u_alu (
                .clk    (clk),
                .rst_n  (rst_n),
                .we     (alu_sel && dmem_we[c]),
                .offset (dmem_addr[c][3:0]),
                .wdata  (dmem_wdata[c]),
                .rdata  (alu_rdata)
            );

            // Local Timer + Periodic INTC
            logic [XLEN-1:0] tmr_cycles, tmr_wake;
            always_ff @(posedge clk or negedge rst_n) begin
                if (!rst_n) begin
                    tmr_cycles   <= '0;
                    tmr_wake     <= '0;
                    int_vec      <= '0;
                    int_enable   <= '0;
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

                    // INTC register writes (0x38..0x3E)
                    if (intc_sel && dmem_we[c]) begin
                        case (dmem_addr[c][2:0])
                            3'h0: int_vec    <= dmem_wdata[c];
                            3'h1: int_enable <= dmem_wdata[c];
                            3'h2: int_pend   <= int_pend & ~dmem_wdata[c];
                            3'h3: begin int_period <= dmem_wdata[c]; int_cnt <= '0; end
                            3'h4: int_pend   <= int_pend | dmem_wdata[c];
                            3'h6: int_in_irq <= 1'b0;
                            default: ;
                        endcase
                    end
                end
            end

            // True synchronous dual-port BRAM read/write (no async reset on lram!)
            wire lram_wr_same = ram_sel && dmem_we[c] && (dmem_addr[c][LAW-1:0] == imem_addr[c][LAW-1:0]);
            wire lram_ihit    = lram_iv && (lram_ia == imem_addr[c][LAW-1:0]) && !lram_wr_same;
            wire lram_dhit    = lram_dv && (lram_da == dmem_addr[c][LAW-1:0]);

            always_ff @(posedge clk) begin
                if (load_we && int'(load_core) == c) begin
                    lram[load_addr[LAW-1:0]] <= load_wdata;
                end else if (ram_sel && dmem_we[c]) begin
                    lram[dmem_addr[c][LAW-1:0]] <= dmem_wdata[c];
                end
                lram_iq <= lram[imem_addr[c][LAW-1:0]];
                lram_dq <= lram[dmem_addr[c][LAW-1:0]];
            end

            always_ff @(posedge clk or negedge rst_n) begin
                if (!rst_n) begin
                    lram_iv <= 1'b0;
                    lram_ia <= '0;
                    lram_dv <= 1'b0;
                    lram_da <= '0;
                end else begin
                    lram_iv <= i_local && !lram_wr_same;
                    lram_ia <= imem_addr[c][LAW-1:0];
                    if (ram_sel && !dmem_we[c]) begin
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
            wire d_remote = dmem_valid[c] && (dmem_addr[c] >= WIN_SIZE);
            wire i_remote = imem_valid[c] && (imem_addr[c] >= WIN_SIZE);

            wire [18:0] r_addr = d_remote ? dmem_addr[c][18:0] : imem_addr[c][18:0];
            wire [2:0]  r_win  = r_addr[18:16] - 3'd1;

            assign rem_req[c]     = (d_remote || i_remote) && win_valid[c][r_win];
            assign rem_is_dmem[c] = d_remote;
            assign rem_we[c]      = d_remote ? dmem_we[c] : 1'b0;
            assign rem_tile[c]    = win_tile[c][r_win];
            assign rem_offset[c]  = win_base[c][r_win] + r_addr[15:0];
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
                        dmem_rdata[c] = mux_rdata;
                    end else if (alu_sel) begin
                        dmem_rdata[c] = alu_rdata;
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
                            default: dmem_rdata[c] = '0;
                        endcase
                    end else begin
                        dmem_rdata[c] = lram_dq;
                        dmem_ready[c] = dmem_we[c] ? 1'b1 : lram_dhit;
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
        else        rr_ptr <= rr_ptr + 1'b1;
    end

    // Per-tile round-robin arbitration helper
    always_comb begin
        sram_gnt_v   = 1'b0; sram_gnt_id   = '0;
        dma_gnt_v    = 1'b0; dma_gnt_id    = '0;
        div_gnt_v    = 1'b0; div_gnt_id    = '0;
        fpu_gnt_v    = 1'b0; fpu_gnt_id    = '0;
        shuart_gnt_v = 1'b0; shuart_gnt_id = '0;
        for (int m0 = 0; m0 < N_MBOX; m0++) begin
            mb_gnt_v[m0]  = 1'b0;
            mb_gnt_id[m0] = '0;
        end
        for (int i = 0; i < N_CORES; i++) begin
            automatic logic [CIDW-1:0] idx = rr_ptr + CIDW'(i);
            if (rem_req[idx]) begin
                if (!sram_gnt_v   && rem_tile[idx] == 12'h100) begin sram_gnt_v   = 1'b1; sram_gnt_id   = idx; end
                if (!shuart_gnt_v && rem_tile[idx] == 12'h300) begin shuart_gnt_v = 1'b1; shuart_gnt_id = idx; end
                if (!dma_gnt_v    && rem_tile[idx] == 12'h500) begin dma_gnt_v    = 1'b1; dma_gnt_id    = idx; end
                if (!div_gnt_v    && rem_tile[idx] == 12'h600) begin div_gnt_v    = 1'b1; div_gnt_id    = idx; end
                if (!fpu_gnt_v    && rem_tile[idx] == 12'h700) begin fpu_gnt_v    = 1'b1; fpu_gnt_id    = idx; end
                for (int m1 = 0; m1 < N_MBOX; m1++) begin
                    if (!mb_gnt_v[m1] && rem_tile[idx] == 12'(12'h200 + m1)) begin
                        mb_gnt_v[m1]  = 1'b1;
                        mb_gnt_id[m1] = idx;
                    end
                end
            end
        end
    end

    // DMA Engine (Tile 0x500) with autonomous master port into Shared SRAM
    logic [XLEN-1:0] dma_reg_rdata;
    logic            dma_reg_ready;
    logic            dma_sram_req, dma_sram_we;
    logic [15:0]     dma_sram_offset;
    logic [XLEN-1:0] dma_sram_wdata;

    // Shared SRAM (Tile 0x100): cores get priority, DMA runs on every idle SRAM cycle!
    wire dma_sram_gnt = dma_sram_req && !sram_gnt_v;
    wire sram_req     = sram_gnt_v || dma_sram_gnt;
    logic [XLEN-1:0] sram_rdata;
    logic            sram_ready;

    mayn_dma #(.XLEN(XLEN)) u_dma (
        .clk         (clk),
        .rst_n       (rst_n),
        .reg_req     (dma_gnt_v),
        .reg_we      (rem_we[dma_gnt_id]),
        .reg_offset  (rem_offset[dma_gnt_id][2:0]),
        .reg_wdata   (rem_wdata[dma_gnt_id]),
        .reg_rdata   (dma_reg_rdata),
        .reg_ready   (dma_reg_ready),
        .sram_req    (dma_sram_req),
        .sram_we     (dma_sram_we),
        .sram_offset (dma_sram_offset),
        .sram_wdata  (dma_sram_wdata),
        .sram_rdata  (sram_rdata),
        .sram_ready  (sram_ready),
        .sram_grant  (dma_sram_gnt)
    );

    mayn_sram #(.XLEN(XLEN), .WORDS(SHRAM_WORDS)) u_shram (
        .clk    (clk),
        .rst_n  (rst_n),
        .req    (sram_req),
        .we     (sram_gnt_v ? rem_we[sram_gnt_id]     : dma_sram_we),
        .offset (sram_gnt_v ? rem_offset[sram_gnt_id] : dma_sram_offset),
        .wdata  (sram_gnt_v ? rem_wdata[sram_gnt_id]  : dma_sram_wdata),
        .rdata  (sram_rdata),
        .ready  (sram_ready)
    );

    // Mailboxes (Tiles 0x200 .. 0x200 + N_MBOX - 1)
    logic [XLEN-1:0] mb_rdata [0:N_MBOX-1];
    logic [N_MBOX-1:0] mb_ready;

    genvar m;
    generate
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

    // Hardware Divider (Tile 0x600) & IEEE-754 FPU (Tile 0x700)
    logic [XLEN-1:0] div_rdata, fpu_rdata;
    logic            div_ready, fpu_ready;

    mayn_div #(.XLEN(XLEN)) u_div (
        .clk    (clk),
        .rst_n  (rst_n),
        .req    (div_gnt_v),
        .we     (rem_we[div_gnt_id]),
        .offset (rem_offset[div_gnt_id][3:0]),
        .wdata  (rem_wdata[div_gnt_id]),
        .rdata  (div_rdata),
        .ready  (div_ready)
    );

    mayn_fpu #(.XLEN(XLEN)) u_fpu (
        .clk    (clk),
        .rst_n  (rst_n),
        .req    (fpu_gnt_v),
        .we     (rem_we[fpu_gnt_id]),
        .offset (rem_offset[fpu_gnt_id][3:0]),
        .wdata  (rem_wdata[fpu_gnt_id][31:0]),
        .rdata  (fpu_rdata),
        .ready  (fpu_ready)
    );

    // Shared UART (Tile 0x300)
    wire sh_uart_tx_v = shuart_gnt_v && rem_we[shuart_gnt_id] && (rem_offset[shuart_gnt_id][1:0] == 2'h0);

    assign uart_tx_valid = c0_uart_tx_v || sh_uart_tx_v;
    assign uart_tx_data  = c0_uart_tx_v ? c0_uart_tx_d : rem_wdata[shuart_gnt_id][7:0];
    assign uart_rx_req   = c0_uart_rx_req;

    // Per-core crossbar response mux
    always_comb begin
        for (int c2 = 0; c2 < N_CORES; c2++) begin
            rem_rdata_c[c2] = '0;
            rem_ready_c[c2] = 1'b0;
            if (sram_gnt_v && (int'(sram_gnt_id) == c2)) begin
                rem_rdata_c[c2] = sram_rdata;
                rem_ready_c[c2] = sram_ready;
            end else if (dma_gnt_v && (int'(dma_gnt_id) == c2)) begin
                rem_rdata_c[c2] = dma_reg_rdata;
                rem_ready_c[c2] = dma_reg_ready;
            end else if (div_gnt_v && (int'(div_gnt_id) == c2)) begin
                rem_rdata_c[c2] = div_rdata;
                rem_ready_c[c2] = div_ready;
            end else if (fpu_gnt_v && (int'(fpu_gnt_id) == c2)) begin
                rem_rdata_c[c2] = fpu_rdata;
                rem_ready_c[c2] = fpu_ready;
            end else if (shuart_gnt_v && (int'(shuart_gnt_id) == c2)) begin
                rem_rdata_c[c2] = '0;
                rem_ready_c[c2] = 1'b1;
            end else begin
                for (int m2 = 0; m2 < N_MBOX; m2++) begin
                    if (mb_gnt_v[m2] && (int'(mb_gnt_id[m2]) == c2)) begin
                        rem_rdata_c[c2] = mb_rdata[m2];
                        rem_ready_c[c2] = mb_ready[m2];
                    end
                end
            end
        end
    end
endmodule
