`timescale 1ns/1ps
// Board-level smoke test for the audio synth firmware: checks that the CPU keeps up
// with the 22 050 Hz sample tick, that samples actually reach the PWM, and that the
// PWM output is alive. Run with the synth program.mem / data.mem in the sim directory.
module synth_smoke_test;
    reg clk100 = 0;
    always #5 clk100 = ~clk100; // 100 MHz board clock
    reg [1:0] sw = 2'b11;       // SW[0] reset, SW[1] drives AUD_SD (loud)

    wire led, hs, vs, aud_pwm, aud_sd;
    wire [3:0] r, g, b;

    lab12_top dut(
        .CLK100MHZ(clk100), .PS2_CLK(1'b1), .PS2_DATA(1'b1), .SW(sw), .LED(led),
        .VGA_R(r), .VGA_G(g), .VGA_B(b), .VGA_HS(hs), .VGA_VS(vs),
        .AUD_PWM(aud_pwm), .AUD_SD(aud_sd));

    localparam integer BUDGET = 2268;   // 50 MHz / 22 050 Hz
    localparam integer CYCLES = 12000000; // 0.24 s of audio

    integer cycles = 0, writes = 0, last = 0, gap, max_gap = 0, sum_gap = 0, late = 0;
    integer min_sample = 255, max_sample = 0, changes = 0, last_sample = 128;
    integer pwm_edges = 0;
    reg pwm_q = 0;
    reg [7:0] s;

    always @(posedge dut.clk) begin
        cycles = cycles + 1;
        pwm_q <= aud_pwm;
        if (aud_pwm != pwm_q) pwm_edges = pwm_edges + 1;
        if (dut.audio_write) begin
            s = dut.aligned[7:0];
            if (writes > 0) begin
                gap = cycles - last;
                sum_gap = sum_gap + gap;
                if (gap > max_gap) max_gap = gap;
                if (gap > BUDGET + 16) late = late + 1;
            end
            last = cycles;
            writes = writes + 1;
            if (s < min_sample) min_sample = s;
            if (s > max_sample) max_sample = s;
            if (s != last_sample) changes = changes + 1;
            last_sample = s;
        end
    end

    integer expected;
    initial begin
        repeat (20) @(negedge dut.clk);
        sw[0] = 0; // release reset
        repeat (CYCLES) @(posedge dut.clk);

        expected = cycles / BUDGET;
        $display("INFO samples=%0d expected~%0d cycles=%0d", writes, expected, cycles);
        $display("INFO gap: mean=%0d max=%0d budget=%0d", (writes > 1) ? sum_gap / (writes - 1) : 0,
                 max_gap, BUDGET);
        $display("INFO late samples=%0d level min=%0d max=%0d changes=%0d pwm_edges=%0d",
                 late, min_sample, max_sample, changes, pwm_edges);

        if (writes < expected - expected / 50)
            $fatal(1, "too few samples: %0d, expected about %0d", writes, expected);
        if (late > writes / 100)
            $fatal(1, "%0d samples missed the %0d-cycle budget", late, BUDGET);
        if (max_gap > BUDGET * 2)
            $fatal(1, "sample gap %0d cycles, the CPU fell behind", max_gap);
        if (aud_sd !== sw[1]) $fatal(1, "AUD_SD must follow SW[1]");
        if (pwm_edges < 1000) $fatal(1, "PWM output is not running: %0d edges", pwm_edges);
        if (changes == 0) $fatal(1, "the CPU never varied the PWM sample");

        $display("PASS synth_smoke_test: %0d samples at 22 050 Hz, max gap %0d cycles",
                 writes, max_gap);
        $finish;
    end
endmodule
