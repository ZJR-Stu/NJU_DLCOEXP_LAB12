`timescale 1ns/1ps
module lab12_top #(
    parameter integer TIMER_HZ = 25000000,
    parameter integer CPU_HZ = 50000000,  // clocks the audio sample tick
    parameter integer AUDIO_HZ = 22050,   // wav sample rate
    parameter integer ROM_WORDS = 65536, // 256 KiB instruction memory
    parameter integer RAM_WORDS = 32768  // 128 KiB data memory
)(
    input wire CLK100MHZ, PS2_CLK, PS2_DATA,
    input wire [1:0] SW,
    output wire [0:0] LED,
    output wire [3:0] VGA_R, VGA_G, VGA_B,
    output wire VGA_HS, VGA_VS,
    output wire AUD_PWM, AUD_SD
);
    // divider[0] clocks the CPU at 50 MHz, divider[1] keeps the peripherals at 25 MHz.
    reg [1:0] divider = 0;
    always @(posedge CLK100MHZ) divider <= divider + 1'b1;
    wire clk, pclk;
    BUFG cpu_buf(.I(divider[0]), .O(clk));
    BUFG periph_buf(.I(divider[1]), .O(pclk));

    // One reset synchronizer per clock domain; both release SW[0] synchronously.
    (* ASYNC_REG = "TRUE" *) reg [2:0] reset_pipe = 3'b111;
    (* ASYNC_REG = "TRUE" *) reg [2:0] periph_reset_pipe = 3'b111;
    always @(posedge clk) reset_pipe <= {reset_pipe[1:0], SW[0]};
    always @(posedge pclk) periph_reset_pipe <= {periph_reset_pipe[1:0], SW[0]};
    wire reset = reset_pipe[2];
    wire periph_reset = periph_reset_pipe[2];
    assign LED[0] = !reset;

    wire [31:0] pc, instruction, address, write_data, read_data, ram_read, seconds, seconds_raw;
    wire [2:0] memop;
    wire store, ram_write, screen_write, first_write, cursor_write, key_pop;
    wire key_ready, key_ready_cpu;
    wire [7:0] key_data, key_data_cpu;
    wire audio_write, audio_clear, audio_ready;
    wire [3:0] lanes;
    wire [31:0] aligned;
    wire [6:0] first_row;
    wire [15:0] cursor;
    wire pop;
    localparam integer RAM_ADDR_BITS = $clog2(RAM_WORDS) + 2;
    rv32ip #(.SYNC_MEMORY_RESET(1)) cpu(
        .clock(clk), .reset(reset), .imemaddr(pc), .imemdataout(instruction), .imemclk(),
        .dmemaddr(address), .dmemdataout(read_data), .dmemdatain(write_data),
        .dmemrdclk(), .dmemwrclk(), .dmemop(memop), .dmemwe(store), .dbgdata());
    // The pipeline advances on the falling edge. Both RAM and the bus sample on the rising edge.
    lab12_memory #(.ROM_WORDS(ROM_WORDS), .RAM_WORDS(RAM_WORDS)) memory(
        .clk(clk), .pc(pc), .address(address), .aligned(aligned), .lanes(lanes),
        .memop(memop), .ram_write(ram_write), .instruction(instruction), .ram_read(ram_read));
    lab12_mmio #(.RAM_ADDR_BITS(RAM_ADDR_BITS)) bus(.clk(clk), .reset(reset), .store(store), .address(address),
        .ram_read(ram_read), .write_data(write_data), .aligned(aligned), .lanes(lanes),
        .seconds(seconds), .memop(memop), .key_ready(key_ready_cpu),
        .key_data(key_data_cpu), .audio_ready(audio_ready),
        .audio_write(audio_write), .audio_clear(audio_clear),
        .ram_write(ram_write), .screen_write(screen_write),
        .first_write(first_write), .cursor_write(cursor_write), .key_pop(key_pop), .cpu_read(read_data));
    // The amplifier only needs its shutdown pin pulled high; SW[1] mutes in hardware.
    audio_mmio #(.CLOCK_HZ(CPU_HZ), .SAMPLE_HZ(AUDIO_HZ)) audio(
        .clk(clk), .reset(reset), .sample_write(audio_write), .ready_clear(audio_clear),
        .sample(aligned[7:0]), .volume(SW[1]), .ready(audio_ready), .pwm(AUD_PWM));
    assign AUD_SD = 1'b1;

    // The keyboard, timer and display stay on the 25 MHz clock; only these few signals cross.
    lab12_cdc cdc(.clk(clk), .reset(reset),
        .first_write(first_write), .cursor_write(cursor_write), .key_pop(key_pop), .write_data(write_data),
        .key_ready_cpu(key_ready_cpu), .key_data_cpu(key_data_cpu), .seconds_cpu(seconds),
        .pclk(pclk), .periph_reset(periph_reset),
        .key_ready(key_ready), .key_data(key_data), .seconds(seconds_raw),
        .first_row(first_row), .cursor(cursor), .pop(pop));
    keyboard_mmio keyboard(.clk(pclk), .reset(periph_reset), .ps2_clk(PS2_CLK), .ps2_data(PS2_DATA),
        .pop(pop), .ready(key_ready), .data(key_data));
    timer_mmio #(.CLOCK_HZ(TIMER_HZ)) timer(.clk(pclk), .reset(periph_reset), .seconds(seconds_raw));

    wire [9:0] x,y;
    wire valid;
    wire [11:0] rgb;
    vga_mmio screen(.clk(clk), .pclk(pclk), .pclk_reset(periph_reset), .valid(valid), .x(x), .y(y),
        .screen_write(screen_write), .first_row(first_row), .cursor(cursor),
        .address(address[14:0]), .aligned(aligned), .lanes(lanes), .rgb(rgb));
    vga_ctrl vga(.pclk(pclk), .reset(periph_reset), .vga_data(rgb), .h_addr(x), .v_addr(y),
        .hsync(VGA_HS), .vsync(VGA_VS), .valid(valid), .vga_r(VGA_R), .vga_g(VGA_G), .vga_b(VGA_B));
endmodule
