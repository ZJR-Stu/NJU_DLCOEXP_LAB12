`timescale 1ns/1ps
module lab12_mmio #(
    parameter integer RAM_ADDR_BITS = 17 // 128 KiB data RAM window
)(
    input wire clk, reset, store,
    input wire [31:0] address, write_data, ram_read, seconds,
    input wire [2:0] memop,
    input wire key_ready,
    input wire [7:0] key_data,
    input wire audio_ready,
    output wire ram_write, screen_write, first_write, cursor_write, key_pop,
    output wire audio_write, audio_clear,
    output wire [31:0] cpu_read,
    output reg [3:0] lanes,
    output reg [31:0] aligned
);
    // RAM and character memory share the RV32I byte lanes.
    always @* begin
        case (memop)
            3'b000: begin lanes = 4'b0001 << address[1:0]; aligned = {4{write_data[7:0]}}; end
            3'b001: begin lanes = address[1] ? 4'b1100 : 4'b0011; aligned = {2{write_data[15:0]}}; end
            3'b010: begin lanes = 4'b1111; aligned = write_data; end
            default: begin lanes = 0; aligned = 0; end
        endcase
    end
    localparam [31:0] RAM_BASE = 32'h00100000;
    wire ram_select = address[31:RAM_ADDR_BITS] == RAM_BASE[31:RAM_ADDR_BITS];
    wire writing = store && !reset;
    wire word_write = writing && memop == 3'b010;
    assign ram_write = writing && ram_select;
    assign screen_write = writing && address[31:15] == (32'h00200000 >> 15);
    assign first_write = word_write && address == 32'h00208000;
    assign cursor_write = word_write && address == 32'h00208004;
    assign key_pop = word_write && address == 32'h00300008;
    assign audio_write = writing && address == 32'h00500000;
    assign audio_clear = writing && address == 32'h00500004;

    // Match the synchronous RAM read latency used by the CPU's MEM stage.
    reg selected_ram;
    reg [31:0] peripheral_data;
    always @(posedge clk) begin
        selected_ram <= ram_select;
        case (address)
            32'h00300000: peripheral_data <= {31'b0, key_ready};
            32'h00300004: peripheral_data <= {24'b0, key_data};
            32'h00400000: peripheral_data <= seconds;
            32'h00500004: peripheral_data <= {31'b0, audio_ready};
            default: peripheral_data <= 0;
        endcase
    end
    assign cpu_read = selected_ram ? ram_read : peripheral_data;
endmodule
