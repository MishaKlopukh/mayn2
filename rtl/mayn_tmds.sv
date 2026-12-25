// Synthesizable DVI / HDMI 8b/10b TMDS Channel Encoder
// Instantiate 3x (R, G, B) to drive ULX3S GPDI differential pairs at 10x pix_clk.

module mayn_tmds (
    input  logic       clk,
    input  logic       rst_n,
    input  logic       de,
    input  logic [1:0] ctrl,
    input  logic [7:0] din,
    output logic [9:0] tmds_out
);
    logic [3:0] n1_d, n1_qm;
    logic [8:0] q_m;
    logic signed [4:0] disp;

    always_comb begin
        n1_d = {3'd0, din[0]} + {3'd0, din[1]} + {3'd0, din[2]} + {3'd0, din[3]} +
               {3'd0, din[4]} + {3'd0, din[5]} + {3'd0, din[6]} + {3'd0, din[7]};
        if (n1_d > 4'd4 || (n1_d == 4'd4 && !din[0])) begin
            q_m[0] = din[0];
            q_m[1] = ~(q_m[0] ^ din[1]);
            q_m[2] = ~(q_m[1] ^ din[2]);
            q_m[3] = ~(q_m[2] ^ din[3]);
            q_m[4] = ~(q_m[3] ^ din[4]);
            q_m[5] = ~(q_m[4] ^ din[5]);
            q_m[6] = ~(q_m[5] ^ din[6]);
            q_m[7] = ~(q_m[6] ^ din[7]);
            q_m[8] = 1'b0;
        end else begin
            q_m[0] = din[0];
            q_m[1] = q_m[0] ^ din[1];
            q_m[2] = q_m[1] ^ din[2];
            q_m[3] = q_m[2] ^ din[3];
            q_m[4] = q_m[3] ^ din[4];
            q_m[5] = q_m[4] ^ din[5];
            q_m[6] = q_m[5] ^ din[6];
            q_m[7] = q_m[6] ^ din[7];
            q_m[8] = 1'b1;
        end
        n1_qm = {3'd0, q_m[0]} + {3'd0, q_m[1]} + {3'd0, q_m[2]} + {3'd0, q_m[3]} +
                {3'd0, q_m[4]} + {3'd0, q_m[5]} + {3'd0, q_m[6]} + {3'd0, q_m[7]};
    end

    wire signed [4:0] balance = $signed({1'b0, n1_qm}) - 5'sd4; // (N1 - N0)/2

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            disp     <= 5'sd0;
            tmds_out <= 10'b1101010100;
        end else if (!de) begin
            disp <= 5'sd0;
            case (ctrl)
                2'b00: tmds_out <= 10'b1101010100;
                2'b01: tmds_out <= 10'b0010101011;
                2'b10: tmds_out <= 10'b0101010100;
                2'b11: tmds_out <= 10'b1010101011;
            endcase
        end else if (disp == 5'sd0 || balance == 5'sd0) begin
            tmds_out <= {~q_m[8], q_m[8], q_m[8] ? q_m[7:0] : ~q_m[7:0]};
            disp     <= q_m[8] ? (disp + balance) : (disp - balance);
        end else if ((disp > 5'sd0 && balance > 5'sd0) || (disp < 5'sd0 && balance < 5'sd0)) begin
            tmds_out <= {1'b1, q_m[8], ~q_m[7:0]};
            disp     <= disp + (q_m[8] ? 5'sd1 : 5'sd0) - balance;
        end else begin
            tmds_out <= {1'b0, q_m[8], q_m[7:0]};
            disp     <= disp - (q_m[8] ? 5'sd0 : 5'sd1) + balance;
        end
    end
endmodule
