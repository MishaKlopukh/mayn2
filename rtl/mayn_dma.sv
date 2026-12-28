// Synthesizable Parameterized MAYN DMA Engine (Tile 0x500, XLEN = 32 or 64)
// Performs autonomous COPY (cmd=1) or FILL (cmd=2) inside Shared SRAM while cores execute.

module mayn_dma #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,

    // Slave MMIO register port
    input  logic            reg_req,
    input  logic            reg_we,
    input  logic [2:0]      reg_offset,
    input  logic [XLEN-1:0] reg_wdata,
    output logic [XLEN-1:0] reg_rdata,
    output logic            reg_ready,

    // Master Shared-SRAM / Tile port
    output logic            sram_req,
    output logic            sram_we,
    output logic [15:0]     sram_tile,
    output logic [XLEN-1:0] sram_offset,
    output logic [XLEN-1:0] sram_wdata,
    input  logic [XLEN-1:0] sram_rdata,
    input  logic            sram_ready,
    input  logic            sram_grant
);
    typedef enum logic [1:0] { D_IDLE, D_READ, D_WRITE } dstate_t;
    dstate_t state;

    logic [XLEN-1:0] src_q, dst_q, len_q, idx_q, buf_q;
    logic [15:0]     src_tile_q, dst_tile_q;
    logic            is_fill_q;

    wire busy = (state != D_IDLE);

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state      <= D_IDLE;
            src_q      <= '0;
            dst_q      <= '0;
            len_q      <= '0;
            idx_q      <= '0;
            buf_q      <= '0;
            src_tile_q <= 16'h0100;
            dst_tile_q <= 16'h0100;
            is_fill_q  <= 1'b0;
        end else begin
            if (reg_req && reg_we) begin
                case (reg_offset)
                    3'h0: src_q <= reg_wdata;
                    3'h1: dst_q <= reg_wdata;
                    3'h2: len_q <= reg_wdata;
                    3'h3: begin
                        if ((reg_wdata == XLEN'(1) || reg_wdata == XLEN'(2)) && len_q != '0) begin
                            idx_q     <= '0;
                            is_fill_q <= (reg_wdata == XLEN'(2));
                            buf_q     <= src_q;
                            if (reg_wdata == XLEN'(2)) state <= D_WRITE;
                            else state <= D_READ;
                        end
                    end
                    3'h6: src_tile_q <= reg_wdata[15:0];
                    3'h7: dst_tile_q <= reg_wdata[15:0];
                    default: ;
                endcase
            end else begin
                case (state)
                    D_READ: begin
                        if (sram_grant && sram_ready) begin
                            buf_q <= sram_rdata;
                            state <= D_WRITE;
                        end
                    end
                    D_WRITE: begin
                        if (sram_grant) begin
                            if (idx_q + XLEN'(1) >= len_q) begin
                                state <= D_IDLE;
                            end else begin
                                idx_q <= idx_q + XLEN'(1);
                                if (is_fill_q) state <= D_WRITE;
                                else state <= D_READ;
                            end
                        end
                    end
                    default: ;
                endcase
            end
        end
    end

    // Slave read & ready
    always_comb begin
        reg_ready = 1'b1;
        reg_rdata = '0;
        if (reg_req && !reg_we) begin
            case (reg_offset)
                3'h0: reg_rdata = src_q;
                3'h1: reg_rdata = dst_q;
                3'h2: reg_rdata = len_q;
                3'h4: reg_rdata = {{(XLEN-1){1'b0}}, busy};
                3'h5: reg_ready = !busy;
                3'h6: reg_rdata = {{(XLEN-16){1'b0}}, src_tile_q};
                3'h7: reg_rdata = {{(XLEN-16){1'b0}}, dst_tile_q};
                default: reg_rdata = '0;
            endcase
        end
    end

    // Master SRAM / Tile port
    always_comb begin
        sram_req    = (state == D_READ) || (state == D_WRITE);
        sram_we     = (state == D_WRITE);
        sram_tile   = (state == D_READ) ? src_tile_q : dst_tile_q;
        sram_offset = (state == D_READ) ? (src_q + idx_q) : (dst_q + idx_q);
        sram_wdata  = buf_q;
    end
endmodule
