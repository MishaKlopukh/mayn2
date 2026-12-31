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
    logic [31:0] words [0:BUF_WORDS-1];
    logic [31:0] lfsr_state;
    logic fault;
    logic [6:0] pos; // Word index, including 64 for empty.
    wire empty = (pos == 7'(BUF_WORDS));
    wire xfer = req && ready;
    assign ready = !(req && (we || offset >= 5'd4 ||
                             (offset == 5'd2 && (fault || empty))));
    wire _unused = &{1'b0, wdata};

    function automatic logic [31:0] lfsr_next(input logic [31:0] s);
        return (s >> 1) ^ (32'h80200003 & {32{s[0]}});
    endfunction

    always_ff @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            lfsr_state <= 32'h1;
            fault <= 1'b0;
            pos <= 7'(BUF_WORDS);
        end else if (xfer && offset == 5'd1 && !fault && empty) begin
            logic [31:0] next_word;
            next_word = lfsr_state;
            for (int i = 0; i < BUF_WORDS; i++) begin
                words[i] <= next_word;
                next_word = lfsr_next(next_word);
            end
            lfsr_state <= next_word;
            pos <= '0;
        end else if (xfer && offset == 5'd2) begin
            words[pos[5:0]] <= '0;
            pos <= pos + 1'b1;
        end
    end

    always_comb begin
        rdata = '0;
        if (xfer) begin
            case (offset)
                5'd0: rdata = XLEN'(RNG_MAGIC);
                5'd1: rdata = XLEN'(fault ? RNG_FAULT : RNG_READY);
                5'd2: rdata = XLEN'(words[pos[5:0]]);
                5'd3: rdata = XLEN'(RNG_CAP_OS);
                default: rdata = '0;
            endcase
        end
    end
endmodule
