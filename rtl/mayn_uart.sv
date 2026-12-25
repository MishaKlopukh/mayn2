// Synthesizable 8N1 Hardware UART TX/RX Transceiver (115200 baud default)
// Yosys + Verilator (-Wall) clean.

module mayn_uart #(
    parameter int CLK_HZ = 100_000_000,
    parameter int BAUD   = 115_200
) (
    input  logic       clk,
    input  logic       rst_n,

    // TX interface (handshake)
    input  logic       tx_valid,
    input  logic [7:0] tx_data,
    output logic       tx_ready,

    // RX interface (1-byte buffer)
    output logic       rx_valid,
    output logic [7:0] rx_data,
    input  logic       rx_ack,

    // Physical pins
    output logic       uart_tx_pin,
    input  logic       uart_rx_pin
);
    localparam int DIV = (CLK_HZ / BAUD) > 0 ? (CLK_HZ / BAUD) : 1;
    localparam int CW  = $clog2(DIV + 1);

    // --- TX FSM ---
    logic          tx_busy;
    logic [CW-1:0] tx_cnt;
    logic [3:0]    tx_bit;
    logic [9:0]    tx_shift;

    assign tx_ready    = !tx_busy;
    assign uart_tx_pin = tx_busy ? tx_shift[0] : 1'b1;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            tx_busy  <= 1'b0;
            tx_cnt   <= '0;
            tx_bit   <= 4'd0;
            tx_shift <= 10'h3FF;
        end else if (!tx_busy) begin
            if (tx_valid) begin
                tx_busy  <= 1'b1;
                tx_cnt   <= CW'(DIV - 1);
                tx_bit   <= 4'd9;
                tx_shift <= {1'b1, tx_data, 1'b0}; // stop, data[7:0], start
            end
        end else begin
            if (tx_cnt == '0) begin
                tx_cnt   <= CW'(DIV - 1);
                tx_shift <= {1'b1, tx_shift[9:1]};
                if (tx_bit == 4'd0) tx_busy <= 1'b0;
                else                tx_bit  <= tx_bit - 4'd1;
            end else begin
                tx_cnt <= tx_cnt - CW'(1);
            end
        end
    end

    // --- RX FSM (2-FF metastability synchronizer + center sampling) ---
    logic          rx_s0, rx_s1;
    logic          rx_busy;
    logic [CW-1:0] rx_cnt;
    logic [3:0]    rx_bit;
    logic [7:0]    rx_shift;

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            rx_s0    <= 1'b1;
            rx_s1    <= 1'b1;
            rx_busy  <= 1'b0;
            rx_cnt   <= '0;
            rx_bit   <= 4'd0;
            rx_shift <= 8'd0;
            rx_valid <= 1'b0;
            rx_data  <= 8'd0;
        end else begin
            rx_s0 <= uart_rx_pin;
            rx_s1 <= rx_s0;

            if (rx_ack) rx_valid <= 1'b0;

            if (!rx_busy) begin
                if (!rx_s1) begin // falling start edge
                    rx_busy <= 1'b1;
                    rx_cnt  <= CW'(DIV + (DIV / 2) - 1);
                    rx_bit  <= 4'd0;
                end
            end else begin
                if (rx_cnt == '0) begin
                    rx_cnt <= CW'(DIV - 1);
                    if (rx_bit < 4'd8) begin
                        rx_shift <= {rx_s1, rx_shift[7:1]};
                        rx_bit   <= rx_bit + 4'd1;
                    end else begin
                        rx_busy  <= 1'b0;
                        rx_data  <= rx_shift;
                        rx_valid <= 1'b1;
                    end
                end else begin
                    rx_cnt <= rx_cnt - CW'(1);
                end
            end
        end
    end
endmodule
