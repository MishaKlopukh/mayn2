// Synthesizable Per-Core Programmable Muxer (0x0008..0x000F)
// Selector zero is local; the remaining selectors configure remote windows.

module mayn_muxer #(
    parameter int XLEN       = 32,
    parameter int CORE_ID    = 0,
    parameter int CORE_COUNT = 4
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            we,
    input  logic [2:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,

    output logic [((XLEN == 64) ? 255 : 15)-1:0][11:0] win_tile,
    output logic [((XLEN == 64) ? 255 : 15)-1:0][XLEN-1:0] win_base,
    output logic [((XLEN == 64) ? 255 : 15)-1:0] win_valid
);
    localparam int NWIN = (XLEN == 64) ? 255 : 15;
    localparam int IDX_W = (XLEN == 64) ? 8 : 4;
    logic [IDX_W-1:0] idx;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            idx <= '0;
            for (int i = 0; i < NWIN; i++) begin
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
                3'h0: idx            <= wdata[IDX_W-1:0];
                3'h1: if (int'(idx) < NWIN) win_tile[idx] <= wdata[11:0];
                3'h2: if (int'(idx) < NWIN) win_base[idx] <= wdata;
                3'h3: if (int'(idx) < NWIN) win_valid[idx] <= wdata[0];
                default: ;
            endcase
        end
    end

    always_comb begin
        case (offset)
            3'h0: rdata = XLEN'(idx);
            3'h1: rdata = (int'(idx) < NWIN) ? XLEN'(win_tile[idx]) : '0;
            3'h2: rdata = (int'(idx) < NWIN) ? win_base[idx] : '0;
            3'h3: rdata = (int'(idx) < NWIN) ? XLEN'(win_valid[idx]) : '0;
            3'h4: rdata = XLEN'(CORE_ID);
            3'h5: rdata = XLEN'(CORE_COUNT);
            default: rdata = '0;
        endcase
    end
endmodule
