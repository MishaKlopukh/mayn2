// Synthesizable MAYN Hardware Random Number Generator Tile
// Tile ID: 0xD40 (Compact Portal, offsets 0..3)
//
// Emulator parity (emu/mod_rng.c):
//   off 0 (MAGIC)  : RNG_MAGIC = 0x524E4731
//   off 1 (STATUS) : RNG_READY=1 when healthy, RNG_FAULT=2 when faulted.
//                    A STATUS read refills the 256-byte buffer only when the
//                    buffer is empty and the tile is not faulted.
//   off 2 (DATA)   : consume one 32-bit LE word (4 bytes), zeroing the
//                    consumed slots, and return it. Empty or faulted ->
//                    emulator BUS_ERR, which halts the core; the RTL core
//                    has no BUS_ERR path, so an indefinite bus stall
//                    (ready=0) is the faithful equivalent.
//   off 3 (CAP_OS) : RNG_CAP_OS = 1.
//   Reads at offsets >= 4 and all writes are unmapped in the emulator
//   (BUS_ERR -> halt); here the bus stalls indefinitely instead.
//
// Entropy: a 32-bit maximal-length Galois LFSR (taps x^32+x^22+x^2+x+1,
// mask 0x80200003). This is a documented placeholder: maynix/man/man4/rng.4
// requires a validated backend (TRNG + conditioning + health tests) before
// production; none exists in this repo yet.

module mayn_rng #(
    parameter int XLEN = 32
) (
    input  logic            clk,
    input  logic            rst_n,
    input  logic            req,
    input  logic            we,
    input  logic [4:0]      offset,
    input  logic [XLEN-1:0] wdata,
    output logic [XLEN-1:0] rdata,
    output logic            ready
);
    localparam logic [31:0] RNG_MAGIC  = 32'h524E4731;
    localparam logic [31:0] RNG_READY  = 32'd1;
    localparam logic [31:0] RNG_FAULT  = 32'd2;
    localparam logic [31:0] RNG_CAP_OS = 32'd1;

    // 256-byte entropy buffer as 32-bit words; the emulator consumes
    // exactly 4 bytes per DATA read regardless of XLEN, so the buffer is
    // 32-bit wide for any XLEN.
    localparam int BUF_WORDS = 64;
    localparam int POS_EMPTY = BUF_WORDS * 4;  // pos == 256 means empty
    localparam logic [7:0] POS_EMPTY_8 = POS_EMPTY[7:0];

    // Using individual signals instead of array for Verilator compatibility
    logic [31:0] buf_0, buf_1, buf_2, buf_3, buf_4, buf_5, buf_6, buf_7;
    logic [31:0] buf_8, buf_9, buf_10, buf_11, buf_12, buf_13, buf_14, buf_15;
    logic [31:0] buf_16, buf_17, buf_18, buf_19, buf_20, buf_21, buf_22, buf_23;
    logic [31:0] buf_24, buf_25, buf_26, buf_27, buf_28, buf_29, buf_30, buf_31;
    logic [31:0] buf_32, buf_33, buf_34, buf_35, buf_36, buf_37, buf_38, buf_39;
    logic [31:0] buf_40, buf_41, buf_42, buf_43, buf_44, buf_45, buf_46, buf_47;
    logic [31:0] buf_48, buf_49, buf_50, buf_51, buf_52, buf_53, buf_54, buf_55;
    logic [31:0] buf_56, buf_57, buf_58, buf_59, buf_60, buf_61, buf_62, buf_63;
    
    logic [31:0] lfsr_state;
    logic         fault;
    logic [7:0]  pos;  // byte index into buf

    wire xfer  = req && ready;
    wire empty = (pos == POS_EMPTY_8);

    // Bus stall: writes and out-of-range offsets are unmapped in the
    // emulator (BUS_ERR -> core halt); DATA reads on an empty or faulted
    // buffer are BUS_ERR too. An indefinite stall is the RTL equivalent.
    wire stall = req && (we || (offset >= 5'd4) ||
                         (offset == 5'd2 && (fault || empty)));

    assign ready = ~stall;

    // Maximal-length Galois LFSR, 32-bit (taps 32,22,2,1).
    function automatic logic [31:0] lfsr_next(input logic [31:0] s);
        return (s >> 1) ^ (32'h80200003 & {32{s[0]}});
    endfunction

    always_ff @(posedge clk or negedge rst_n) begin : state
        if (!rst_n) begin
            lfsr_state <= 32'h1;         // nonzero seed; LFSR never reaches 0
            fault      <= 1'b0;
            pos        <= POS_EMPTY_8;
            // buf needs no reset: consumed slots are zeroed on consumption
            // and the buffer is only readable after a full refill.
        end else if (xfer) begin
            case (offset)
                5'd1: begin  // STATUS: refill when empty and healthy
                    if (!fault && empty) begin
                        for (int i = 0; i < BUF_WORDS; i++) begin
                            lfsr_state <= lfsr_next(lfsr_state);
                            // Direct assignment to avoid function call
                            case (i)
                                0: buf_0 <= lfsr_state;
                                1: buf_1 <= lfsr_state;
                                2: buf_2 <= lfsr_state;
                                3: buf_3 <= lfsr_state;
                                4: buf_4 <= lfsr_state;
                                5: buf_5 <= lfsr_state;
                                6: buf_6 <= lfsr_state;
                                7: buf_7 <= lfsr_state;
                                8: buf_8 <= lfsr_state;
                                9: buf_9 <= lfsr_state;
                                10: buf_10 <= lfsr_state;
                                11: buf_11 <= lfsr_state;
                                12: buf_12 <= lfsr_state;
                                13: buf_13 <= lfsr_state;
                                14: buf_14 <= lfsr_state;
                                15: buf_15 <= lfsr_state;
                                16: buf_16 <= lfsr_state;
                                17: buf_17 <= lfsr_state;
                                18: buf_18 <= lfsr_state;
                                19: buf_19 <= lfsr_state;
                                20: buf_20 <= lfsr_state;
                                21: buf_21 <= lfsr_state;
                                22: buf_22 <= lfsr_state;
                                23: buf_23 <= lfsr_state;
                                24: buf_24 <= lfsr_state;
                                25: buf_25 <= lfsr_state;
                                26: buf_26 <= lfsr_state;
                                27: buf_27 <= lfsr_state;
                                28: buf_28 <= lfsr_state;
                                29: buf_29 <= lfsr_state;
                                30: buf_30 <= lfsr_state;
                                31: buf_31 <= lfsr_state;
                                32: buf_32 <= lfsr_state;
                                33: buf_33 <= lfsr_state;
                                34: buf_34 <= lfsr_state;
                                35: buf_35 <= lfsr_state;
                                36: buf_36 <= lfsr_state;
                                37: buf_37 <= lfsr_state;
                                38: buf_38 <= lfsr_state;
                                39: buf_39 <= lfsr_state;
                                40: buf_40 <= lfsr_state;
                                41: buf_41 <= lfsr_state;
                                42: buf_42 <= lfsr_state;
                                43: buf_43 <= lfsr_state;
                                44: buf_44 <= lfsr_state;
                                45: buf_45 <= lfsr_state;
                                46: buf_46 <= lfsr_state;
                                47: buf_47 <= lfsr_state;
                                48: buf_48 <= lfsr_state;
                                49: buf_49 <= lfsr_state;
                                50: buf_50 <= lfsr_state;
                                51: buf_51 <= lfsr_state;
                                52: buf_52 <= lfsr_state;
                                53: buf_53 <= lfsr_state;
                                54: buf_54 <= lfsr_state;
                                55: buf_55 <= lfsr_state;
                                56: buf_56 <= lfsr_state;
                                57: buf_57 <= lfsr_state;
                                58: buf_58 <= lfsr_state;
                                59: buf_59 <= lfsr_state;
                                60: buf_60 <= lfsr_state;
                                61: buf_61 <= lfsr_state;
                                62: buf_62 <= lfsr_state;
                                63: buf_63 <= lfsr_state;
                            endcase
                        end
                        pos <= 8'd0;
                    end
                end
                5'd2: begin  // DATA: consume one 32-bit word
                    if (!fault && !empty) begin
                        // Direct assignment to avoid function call
                        case (pos[7:2])
                            0: buf_0 <= 32'd0;
                            1: buf_1 <= 32'd0;
                            2: buf_2 <= 32'd0;
                            3: buf_3 <= 32'd0;
                            4: buf_4 <= 32'd0;
                            5: buf_5 <= 32'd0;
                            6: buf_6 <= 32'd0;
                            7: buf_7 <= 32'd0;
                            8: buf_8 <= 32'd0;
                            9: buf_9 <= 32'd0;
                            10: buf_10 <= 32'd0;
                            11: buf_11 <= 32'd0;
                            12: buf_12 <= 32'd0;
                            13: buf_13 <= 32'd0;
                            14: buf_14 <= 32'd0;
                            15: buf_15 <= 32'd0;
                            16: buf_16 <= 32'd0;
                            17: buf_17 <= 32'd0;
                            18: buf_18 <= 32'd0;
                            19: buf_19 <= 32'd0;
                            20: buf_20 <= 32'd0;
                            21: buf_21 <= 32'd0;
                            22: buf_22 <= 32'd0;
                            23: buf_23 <= 32'd0;
                            24: buf_24 <= 32'd0;
                            25: buf_25 <= 32'd0;
                            26: buf_26 <= 32'd0;
                            27: buf_27 <= 32'd0;
                            28: buf_28 <= 32'd0;
                            29: buf_29 <= 32'd0;
                            30: buf_30 <= 32'd0;
                            31: buf_31 <= 32'd0;
                            32: buf_32 <= 32'd0;
                            33: buf_33 <= 32'd0;
                            34: buf_34 <= 32'd0;
                            35: buf_35 <= 32'd0;
                            36: buf_36 <= 32'd0;
                            37: buf_37 <= 32'd0;
                            38: buf_38 <= 32'd0;
                            39: buf_39 <= 32'd0;
                            40: buf_40 <= 32'd0;
                            41: buf_41 <= 32'd0;
                            42: buf_42 <= 32'd0;
                            43: buf_43 <= 32'd0;
                            44: buf_44 <= 32'd0;
                            45: buf_45 <= 32'd0;
                            46: buf_46 <= 32'd0;
                            47: buf_47 <= 32'd0;
                            48: buf_48 <= 32'd0;
                            49: buf_49 <= 32'd0;
                            50: buf_50 <= 32'd0;
                            51: buf_51 <= 32'd0;
                            52: buf_52 <= 32'd0;
                            53: buf_53 <= 32'd0;
                            54: buf_54 <= 32'd0;
                            55: buf_55 <= 32'd0;
                            56: buf_56 <= 32'd0;
                            57: buf_57 <= 32'd0;
                            58: buf_58 <= 32'd0;
                            59: buf_59 <= 32'd0;
                            60: buf_60 <= 32'd0;
                            61: buf_61 <= 32'd0;
                            62: buf_62 <= 32'd0;
                            63: buf_63 <= 32'd0;
                        endcase
                        pos <= pos + 8'd4;
                    end
                end
                default: ;  // MAGIC / CAP_OS reads: no state change
            endcase
        end
    end

    always_comb begin : rdata_mux
        rdata = '0;
        if (xfer) begin
            case (offset)
                5'd0:    rdata = (XLEN == 32) ? 32'h524E4731 : 64'h524E4731;
                5'd1:    rdata = (XLEN == 32) ? 32'h00000001 : 64'h00000001;
                5'd2:    rdata = (fault || empty) ? '0 : ((XLEN == 32) ? 
                    (case (pos[7:2])
                        0: buf_0;
                        1: buf_1;
                        2: buf_2;
                        3: buf_3;
                        4: buf_4;
                        5: buf_5;
                        6: buf_6;
                        7: buf_7;
                        8: buf_8;
                        9: buf_9;
                        10: buf_10;
                        11: buf_11;
                        12: buf_12;
                        13: buf_13;
                        14: buf_14;
                        15: buf_15;
                        16: buf_16;
                        17: buf_17;
                        18: buf_18;
                        19: buf_19;
                        20: buf_20;
                        21: buf_21;
                        22: buf_22;
                        23: buf_23;
                        24: buf_24;
                        25: buf_25;
                        26: buf_26;
                        27: buf_27;
                        28: buf_28;
                        29: buf_29;
                        30: buf_30;
                        31: buf_31;
                        32: buf_32;
                        33: buf_33;
                        34: buf_34;
                        35: buf_35;
                        36: buf_36;
                        37: buf_37;
                        38: buf_38;
                        39: buf_39;
                        40: buf_40;
                        41: buf_41;
                        42: buf_42;
                        43: buf_43;
                        44: buf_44;
                        45: buf_45;
                        46: buf_46;
                        47: buf_47;
                        48: buf_48;
                        49: buf_49;
                        50: buf_50;
                        51: buf_51;
                        52: buf_52;
                        53: buf_53;
                        54: buf_54;
                        55: buf_55;
                        56: buf_56;
                        57: buf_57;
                        58: buf_58;
                        59: buf_59;
                        60: buf_60;
                        61: buf_61;
                        62: buf_62;
                        63: buf_63;
                        default: 32'h0;
                    endcase) : 
                    {buf_0, buf_1});
                5'd3:    rdata = (XLEN == 32) ? 32'h00000001 : 64'h00000001;
                default: rdata = '0;  // off >= 4 stalls (ready=0)
            endcase
        end
    end
endmodule
