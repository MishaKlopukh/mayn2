// Eight compact 32-word remote-tile portals at data addresses 0xE00..0xEFF.
// PORTAL_IDX (0x0E) selects a portal; PORTAL_CFG (0x0F) packs:
// bit 31 valid, bits 27:16 tile ID, bits 15:0 tile base offset.
module mayn_portals #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            cfg_we,
    input  logic            cfg_sel,
    /* verilator lint_off UNUSEDSIGNAL */
    input  logic [XLEN-1:0] cfg_wdata,
    /* verilator lint_on UNUSEDSIGNAL */
    output logic [XLEN-1:0] cfg_rdata,
    input  logic [7:0]      access_addr,
    output logic            access_valid,
    output logic [11:0]     access_tile,
    output logic [15:0]     access_offset
);
    logic [2:0] idx;
    logic [7:0][11:0] portal_tile;
    logic [7:0][15:0] portal_base;
    logic [7:0] portal_valid;
    wire [2:0] access_idx = access_addr[7:5];

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            idx <= 3'd0;
            portal_valid <= 8'h00;
            portal_base <= '0;
            portal_tile[0] <= 12'h100;
            portal_tile[1] <= 12'h200;
            portal_tile[2] <= 12'h300;
            portal_tile[3] <= 12'h380;
            portal_tile[4] <= 12'h500;
            portal_tile[5] <= 12'h600;
            portal_tile[6] <= 12'h700;
            portal_tile[7] <= 12'h900;
        end else if (cfg_we) begin
            if (!cfg_sel) idx <= cfg_wdata[2:0];
            else begin
                portal_valid[idx] <= cfg_wdata[31];
                portal_tile[idx]  <= cfg_wdata[27:16];
                portal_base[idx]  <= cfg_wdata[15:0];
            end
        end
    end

    always_comb begin
        if (!cfg_sel) cfg_rdata = XLEN'(idx);
        else cfg_rdata = XLEN'({portal_valid[idx], 3'b000,
                                portal_tile[idx], portal_base[idx]});
        access_valid  = portal_valid[access_idx];
        access_tile   = portal_tile[access_idx];
        access_offset = portal_base[access_idx] + {11'd0, access_addr[4:0]};
    end
endmodule
