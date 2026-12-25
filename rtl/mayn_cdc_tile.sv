// Synthesizable Asynchronous Clock-Domain Crossing (CDC) Bridge for MAYN Tiles
// Lets any slow stall-on-ready tile (e.g. mayn_fpu, fpu64, npu) run on its own
// independent clock domain (tile_clk) without limiting the core clock (sys_clk).
//
// Protocol: 2-phase toggle handshake (2-FF synchronizers in both directions).
// Request payload (we, offset, wdata) is held stable by sys_clk until ack returns,
// and response (rdata) is held stable by tile_clk until the next request toggles.

module mayn_cdc_tile #(
    parameter int XLEN  = 32,
    parameter int OFF_W = 4
) (
    // System / Core clock domain
    input  logic             sys_clk,
    input  logic             sys_rst_n,
    input  logic             sys_req,
    input  logic             sys_we,
    input  logic [OFF_W-1:0] sys_offset,
    input  logic [XLEN-1:0]  sys_wdata,
    output logic [XLEN-1:0]  sys_rdata,
    output logic             sys_ready,

    // Independent Tile clock domain (e.g. slower fpu_clk)
    input  logic             tile_clk,
    input  logic             tile_rst_n,
    output logic             tile_req,
    output logic             tile_we,
    output logic [OFF_W-1:0] tile_offset,
    output logic [XLEN-1:0]  tile_wdata,
    input  logic [XLEN-1:0]  tile_rdata,
    input  logic             tile_ready
);
    // System domain state
    logic             sys_busy;
    logic             req_tog_sys;
    logic [2:0]       ack_sync_sys;
    logic             lat_we;
    logic [OFF_W-1:0] lat_off;
    logic [XLEN-1:0]  lat_wdata;

    // Tile domain state
    logic [2:0]       req_sync_tile;
    logic             tile_active;
    logic             ack_tog_tile;
    logic [XLEN-1:0]  lat_rdata;

    wire ack_edge_sys  = (ack_sync_sys[2] != ack_sync_sys[1]);
    wire req_edge_tile = (req_sync_tile[2] != req_sync_tile[1]);

    // System clock domain FSM
    always_ff @(posedge sys_clk or negedge sys_rst_n) begin
        if (!sys_rst_n) begin
            sys_busy     <= 1'b0;
            req_tog_sys  <= 1'b0;
            ack_sync_sys <= 3'd0;
            lat_we       <= 1'b0;
            lat_off      <= '0;
            lat_wdata    <= '0;
            sys_ready    <= 1'b0;
            sys_rdata    <= '0;
        end else begin
            ack_sync_sys <= {ack_sync_sys[1:0], ack_tog_tile};
            sys_ready    <= 1'b0;

            if (!sys_busy) begin
                if (sys_req && !sys_ready) begin
                    sys_busy    <= 1'b1;
                    lat_we      <= sys_we;
                    lat_off     <= sys_offset;
                    lat_wdata   <= sys_wdata;
                    req_tog_sys <= ~req_tog_sys;
                end
            end else if (ack_edge_sys) begin
                sys_busy  <= 1'b0;
                sys_rdata <= lat_rdata;
                sys_ready <= 1'b1;
            end
        end
    end

    // Tile clock domain FSM
    assign tile_req    = tile_active;
    assign tile_we     = lat_we;
    assign tile_offset = lat_off;
    assign tile_wdata  = lat_wdata;

    always_ff @(posedge tile_clk or negedge tile_rst_n) begin
        if (!tile_rst_n) begin
            req_sync_tile <= 3'd0;
            tile_active   <= 1'b0;
            ack_tog_tile  <= 1'b0;
            lat_rdata     <= '0;
        end else begin
            req_sync_tile <= {req_sync_tile[1:0], req_tog_sys};

            if (!tile_active) begin
                if (req_edge_tile) begin
                    tile_active <= 1'b1;
                end
            end else if (tile_ready) begin
                lat_rdata    <= tile_rdata;
                tile_active  <= 1'b0;
                ack_tog_tile <= ~ack_tog_tile;
            end
        end
    end
endmodule
