`timescale 1ns/1ps
module lab12_memory #(
    parameter integer ROM_WORDS = 65536, // 256 KiB instruction memory
    parameter integer RAM_WORDS = 32768  // 128 KiB data memory
)(
    input wire clk,
    input wire [31:0] pc, address, aligned,
    input wire [3:0] lanes,
    input wire [2:0] memop,
    input wire ram_write,
    output reg [31:0] instruction,
    output reg [31:0] ram_read
);
    // Plain arrays with BRAM attributes: Vivado infers RAMB36E1 primitives, no IP core.
    // Both depths must be powers of two; sections.ld and make_mem.py carry the same size.
    localparam integer ROM_INDEX_BITS = $clog2(ROM_WORDS);
    localparam integer RAM_INDEX_BITS = $clog2(RAM_WORDS);
    (* rom_style = "block" *) reg [31:0] rom [0:ROM_WORDS-1];
    (* ram_style = "block" *) reg [31:0] ram [0:RAM_WORDS-1];
    initial $readmemh("program.mem", rom);
    initial $readmemh("data.mem", ram);

    wire [ROM_INDEX_BITS-1:0] rom_index = pc[ROM_INDEX_BITS+1:2];
    wire [RAM_INDEX_BITS-1:0] ram_index = address[RAM_INDEX_BITS+1:2];
    reg [31:0] word;
    reg [1:0] offset;
    reg [2:0] read_op;
    integer i;
    always @(posedge clk) begin
        instruction <= rom[rom_index];
        word <= ram[ram_index];
        for (i = 0; i < 4; i = i + 1)
            if (ram_write && lanes[i]) ram[ram_index][i*8 +: 8] <= aligned[i*8 +: 8];
        offset <= address[1:0];
        read_op <= memop;
    end
    wire [31:0] shifted = word >> {offset, 3'b000};
    always @* begin
        case (read_op)
            3'b000: ram_read = {{24{shifted[7]}}, shifted[7:0]};
            3'b001: ram_read = {{16{shifted[15]}}, shifted[15:0]};
            3'b100: ram_read = {24'b0, shifted[7:0]};
            3'b101: ram_read = {16'b0, shifted[15:0]};
            default: ram_read = word;
        endcase
    end
endmodule
