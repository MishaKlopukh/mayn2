// Batched GF(2^255-19) multiply/square tile. Operand limbs stream through
// DATA; CMD starts one 39-column radix-2^13 convolution. wide_mode adapts the
// same datapath to MAYN64's alternating 26/25-bit CFE representation.
module mayn_fieldmul #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [2:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    logic [XLEN-1:0] in_words [0:39];
    logic [XLEN-1:0] out_words [0:19];
    logic [63:0] accum [0:38];
    logic [5:0] in_count_q, out_count_q, col_q;
    logic busy_q, done_q, wide_q, square_q;

    function automatic logic field_bit(input logic second, input int bitpos);
        int start, width, idx;
        logic found;
        begin
            field_bit = 1'b0;
            found = 1'b0;
            start = 0;
            if (wide_q) begin
                for (int i = 0; i < 10; i++) begin
                    width = ((i % 2) == 1) ? 25 : 26;
                    if (!found && bitpos >= start && bitpos < start + width) begin
                        idx = (second ? 10 : 0) + i;
                        field_bit = in_words[idx][bitpos-start];
                        found = 1'b1;
                    end
                    start += width;
                end
            end else begin
                idx = bitpos / 13;
                if (idx < 20) field_bit = in_words[(second ? 20 : 0) + idx][bitpos % 13];
            end
        end
    endfunction

    function automatic logic [12:0] field_limb13(input logic second, input int n);
        logic [12:0] v;
        begin
            v = '0;
            for (int j = 0; j < 13; j++) v[j] = field_bit(second, n*13+j);
            field_limb13 = v;
        end
    endfunction

    logic [63:0] col_sum;
    always_comb begin
        int j;
        col_sum = '0;
        for (int i = 0; i < 20; i++) begin
            j = int'(col_q) - i;
            if (j >= 0 && j < 20)
                col_sum += 64'(field_limb13(1'b0, i)) *
                           64'(square_q ? field_limb13(1'b0, j) : field_limb13(1'b1, j));
        end
    end

    always_comb begin
        ready = 1'b1;
        rdata = '0;
        if (req && !we && offset == 3'd2) ready = done_q && !busy_q;
        if (offset == 3'd3) rdata = XLEN'(done_q && !busy_q);
        if (offset == 3'd2 && out_count_q < 20) rdata = out_words[out_count_q[4:0]];
    end

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            in_count_q <= '0;
            out_count_q <= '0;
            col_q <= '0;
            busy_q <= 1'b0;
            done_q <= 1'b0;
            wide_q <= 1'b0;
            square_q <= 1'b0;
            for (int k = 0; k < 40; k++) in_words[k] <= '0;
            for (int k = 0; k < 20; k++) out_words[k] <= '0;
            for (int k = 0; k < 39; k++) accum[k] <= '0;
        end else begin
            if (req && we && offset == 3'd1 && !busy_q && in_count_q < 40) begin
                in_words[in_count_q] <= wdata;
                in_count_q <= in_count_q + 6'd1;
            end
            if (req && we && offset == 3'd0 && !busy_q && wdata[XLEN-1:2] == '0) begin
                wide_q <= wdata[1];
                square_q <= wdata[0];
                in_count_q <= '0;
                col_q <= '0;
                out_count_q <= '0;
                busy_q <= 1'b1;
                done_q <= 1'b0;
            end else if (busy_q) begin
                accum[col_q] <= col_sum;
                if (col_q == 6'd38) begin : finish_product
                    logic [63:0] norm [0:39];
                    logic [31:0] limbs [0:19];
                    logic [63:0] carry;
                    logic [XLEN-1:0] packed_limb;
                    int base, width;
                    logic [4:0] limb_idx;
                    logic [4:0] limb_bit;
                    for (int k = 0; k < 38; k++) norm[k] = accum[k];
                    norm[38] = col_sum;
                    norm[39] = '0;
                    carry = '0;
                    for (int k = 0; k < 40; k++) begin
                        carry = carry + norm[k];
                        norm[k] = carry & 64'd8191;
                        carry = carry >> 13;
                    end
                    for (int k = 0; k < 20; k++)
                        limbs[k] = 32'(norm[k]) + 32'd608 * 32'(norm[k+20]);
                    for (int pass = 0; pass < 3; pass++) begin
                        carry = '0;
                        for (int k = 0; k < 20; k++) begin
                            carry = carry + 64'(limbs[k]);
                            limbs[k] = (k == 19) ? 32'(carry & 64'd255) : 32'(carry & 64'd8191);
                            carry = (k == 19) ? (carry >> 8) : (carry >> 13);
                        end
                        limbs[0] = limbs[0] + 32'(carry * 64'd19);
                    end
                    if (!wide_q) begin
                        for (int k = 0; k < 20; k++) out_words[k] <= XLEN'(limbs[k]);
                    end else begin
                        base = 0;
                        for (int k = 0; k < 10; k++) begin
                            width = ((k % 2) == 1) ? 25 : 26;
                            packed_limb = '0;
                            for (int bitn = 0; bitn < width; bitn++) begin
                                limb_idx = 5'((base + bitn) / 13);
                                limb_bit = 5'((base + bitn) % 13);
                                packed_limb[bitn] = limbs[limb_idx][limb_bit];
                            end
                            out_words[k] <= packed_limb;
                            base += width;
                        end
                    end
                    busy_q <= 1'b0;
                    done_q <= 1'b1;
                    col_q <= '0;
                end else col_q <= col_q + 6'd1;
            end
            if (req && !we && offset == 3'd2 && ready) begin
                if (out_count_q + 1 >= (wide_q ? 10 : 20)) out_count_q <= '0;
                else out_count_q <= out_count_q + 6'd1;
            end
        end
    end
endmodule
