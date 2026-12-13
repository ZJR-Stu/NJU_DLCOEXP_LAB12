`timescale 1ns/1ps
// 8-bit PWM audio for the Nexys A7 amplifier (AUD_PWM / AUD_SD).
//
// Handshake (matches audio-decoder/src/hal/hal_board.c):
//   ready = 1  -> the CPU may publish one sample; writing the sample clears ready.
//   The fractional accumulator sets ready once per 1/SAMPLE_HZ second.
// The sample written by the CPU is latched into the carrier period that starts at
// the next 256-cycle wrap, so the duty cycle never changes inside a PWM period.
// SW[1] mutes by holding the midpoint, which is silence for unsigned samples.
module audio_mmio #(
    parameter integer CLOCK_HZ = 50000000,
    parameter integer SAMPLE_HZ = 22050
)(
    input wire clk,
    input wire reset,
    input wire sample_write,
    input wire ready_clear,
    input wire [7:0] sample,
    input wire volume,
    output reg ready,
    output wire pwm
);
    localparam integer TICK = SAMPLE_HZ > 0 ? SAMPLE_HZ : 1;
    localparam [7:0] SILENCE = 8'h80;

    reg [7:0] carrier = 8'd0;    // PWM carrier, 256 clocks per period
    reg [7:0] pending = SILENCE; // last sample written by the CPU
    reg [7:0] level = SILENCE;   // duty of the current carrier period
    reg [31:0] phase = 32'd0;    // fractional sample-rate accumulator
    (* ASYNC_REG = "TRUE" *) reg [1:0] volume_sync = 2'b00;

    wire [31:0] phase_next = phase + TICK;
    wire tick = phase_next >= CLOCK_HZ;

    always @(posedge clk) begin
        if (reset) begin
            carrier <= 8'd0;
            pending <= SILENCE;
            level <= SILENCE;
            phase <= 32'd0;
            ready <= 1'b1;
            volume_sync <= 2'b00;
        end else begin
            volume_sync <= {volume_sync[0], volume};
            phase <= tick ? phase_next - CLOCK_HZ : phase_next;
            if (tick) ready <= 1'b1;
            carrier <= carrier + 8'd1;
            if (carrier == 8'hff) level <= volume_sync[1] ? pending : SILENCE;
            if (sample_write) begin
                pending <= sample;
                ready <= 1'b0;
            end
            if (ready_clear) ready <= 1'b0;
        end
    end

    assign pwm = carrier < level;
endmodule
