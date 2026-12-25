// Synthesizable Per-Core Programmable Muxer (0x0008..0x000F)
// Exposes 8 segment windows + read-only CORE_ID (0x0C) and CORE_COUNT (0x0D).

module mayn_muxer #(
    parameter int XLEN       = 32,
    parameter int CORE_ID    = 0,
    parameter int CORE_COUNT = 4
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            we,
    input  logic [2:0]      offset,
    input  logic [15:0]     wdata,
    output logic [XLEN-1:0] rdata,

    output logic [7:0][11:0]     win_tile,
    output logic [7:0][15:0]     win_base,
    output logic [7:0]           win_valid
);
    logic [2:0] idx;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            idx <= 3'd0;
            for (int i = 0; i < 8; i++) begin
                win_tile[i]  <= '0;
                win_base[i]  <= '0;
                win_valid[i] <= 1'b0;
            end
            // Default: Window 0 -> Shared SRAM (0x100), Window 1 -> Mailbox 0 (0x200)
            win_tile[0]  <= 12'h100;
            win_valid[0] <= 1'b1;
            win_tile[1]  <= 12'h200;
            win_valid[1] <= 1'b1;
        end else if (we) begin
            case (offset)
                3'h0: idx            <= wdata[2:0];
                3'h1: win_tile[idx]  <= wdata[11:0];
                3'h2: win_base[idx]  <= wdata[15:0];
                3'h3: win_valid[idx] <= wdata[0];
                default: ;
            endcase
        end
    end

    always_comb begin
        case (offset)
            3'h0: rdata = {{(XLEN-3){1'b0}}, idx};
            3'h1: rdata = {{(XLEN-12){1'b0}}, win_tile[idx]};
            3'h2: rdata = {{(XLEN-16){1'b0}}, win_base[idx]};
            3'h3: rdata = {{(XLEN-1){1'b0}}, win_valid[idx]};
            3'h4: rdata = XLEN'(CORE_ID);
            3'h5: rdata = XLEN'(CORE_COUNT);
            default: rdata = '0;
        endcase
    end
endmodule
