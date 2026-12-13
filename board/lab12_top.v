`timescale 1ns/1ps
module lab12_top #(
    parameter integer TIMER_HZ = 25000000,
    parameter integer ROM_WORDS = 65536, // 256 KiB instruction memory
    parameter integer RAM_WORDS = 32768  // 128 KiB data memory
)(
    input wire CLK100MHZ, PS2_CLK, PS2_DATA,
    input wire [0:0] SW,
    output wire [0:0] LED,
    output wire [3:0] VGA_R, VGA_G, VGA_B,
    output wire VGA_HS, VGA_VS
);
    reg [1:0] divider = 0;
    always @(posedge CLK100MHZ) divider <= divider + 1'b1;
    wire clk;
    BUFG pixel_buf(.I(divider[1]), .O(clk));
    (* ASYNC_REG = "TRUE" *) reg [2:0] reset_pipe = 3'b111;
    // The divider runs continuously. Synchronize both switch edges before driving BRAM controls.
    always @(posedge clk) reset_pipe <= {reset_pipe[1:0],SW[0]};
    wire reset = reset_pipe[2];
    assign LED[0] = !reset;

    wire [31:0] pc, instruction, address, write_data, read_data, ram_read, seconds;
    wire [2:0] memop;
    wire store, ram_write, screen_write, first_write, cursor_write, key_pop, key_ready;
    wire [7:0] key_data;
    wire [3:0] lanes;
    wire [31:0] aligned;
    localparam integer RAM_ADDR_BITS = $clog2(RAM_WORDS) + 2;
    rv32ip #(.SYNC_MEMORY_RESET(1)) cpu(
        .clock(clk), .reset(reset), .imemaddr(pc), .imemdataout(instruction), .imemclk(),
        .dmemaddr(address), .dmemdataout(read_data), .dmemdatain(write_data),
        .dmemrdclk(), .dmemwrclk(), .dmemop(memop), .dmemwe(store), .dbgdata());
    // The pipeline advances on the falling edge. Both RAM and MMIO sample on the rising edge.
    lab12_memory #(.ROM_WORDS(ROM_WORDS), .RAM_WORDS(RAM_WORDS)) memory(
        .clk(clk), .pc(pc), .address(address), .aligned(aligned), .lanes(lanes),
        .memop(memop), .ram_write(ram_write), .instruction(instruction), .ram_read(ram_read));
    lab12_mmio #(.RAM_ADDR_BITS(RAM_ADDR_BITS)) bus(.clk(clk), .reset(reset), .store(store), .address(address),
        .ram_read(ram_read), .write_data(write_data), .aligned(aligned), .lanes(lanes),
        .seconds(seconds), .memop(memop), .key_ready(key_ready),
        .key_data(key_data), .ram_write(ram_write), .screen_write(screen_write),
        .first_write(first_write), .cursor_write(cursor_write), .key_pop(key_pop), .cpu_read(read_data));
    keyboard_mmio keyboard(.clk(clk), .reset(reset), .ps2_clk(PS2_CLK), .ps2_data(PS2_DATA),
        .pop(key_pop), .ready(key_ready), .data(key_data));
    timer_mmio #(.CLOCK_HZ(TIMER_HZ)) timer(.clk(clk), .reset(reset), .seconds(seconds));

    wire [9:0] x,y;
    wire valid;
    wire [11:0] rgb;
    vga_mmio screen(.clk(clk), .reset(reset), .valid(valid), .x(x), .y(y),
        .screen_write(screen_write), .first_write(first_write), .cursor_write(cursor_write),
        .address(address[14:0]), .write_data(write_data), .lanes(lanes), .aligned(aligned), .rgb(rgb));
    vga_ctrl vga(.pclk(clk), .reset(reset), .vga_data(rgb), .h_addr(x), .v_addr(y),
        .hsync(VGA_HS), .vsync(VGA_VS), .valid(valid), .vga_r(VGA_R), .vga_g(VGA_G), .vga_b(VGA_B));
endmodule
