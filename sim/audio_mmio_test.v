`timescale 1ns/1ps
// Unit test for audio_mmio: handshake timing, duty hold inside a carrier period,
// and the volume switch.
module audio_mmio_test;
    reg clk = 0;
    always #10 clk = ~clk; // 50 MHz

    reg reset = 1, sample_write = 0, ready_clear = 0, volume = 1;
    reg [7:0] sample = 8'h80;
    wire ready, pwm;

    audio_mmio #(.CLOCK_HZ(50000000), .SAMPLE_HZ(22050)) dut(
        .clk(clk), .reset(reset), .sample_write(sample_write), .ready_clear(ready_clear),
        .sample(sample), .volume(volume), .ready(ready), .pwm(pwm));

    integer high, i, cycles;
    integer expect_high;

    task publish;
        input [7:0] value;
        begin
            wait (ready === 1'b1);
            @(negedge clk) sample = value; sample_write = 1;
            @(negedge clk) sample_write = 0;
            @(negedge clk) ready_clear = 1;
            @(negedge clk) ready_clear = 0;
        end
    endtask

    // Count high clocks over one full carrier period, starting at the next wrap.
    task measure;
        output integer h;
        begin
            @(negedge clk);
            wait (dut.carrier == 8'd0);
            h = 0;
            for (i = 0; i < 256; i = i + 1) begin
                @(negedge clk);
                if (dut.pwm) h = h + 1;
            end
        end
    endtask

    task check_duty;
        input [7:0] value;
        input integer mute;
        begin
            publish(value);
            measure(high);
            expect_high = mute ? 128 : value;
            if (high !== expect_high)
                $fatal(1, "duty %0d: measured %0d, expected %0d", value, high, expect_high);
        end
    endtask

    initial begin
        repeat (4) @(negedge clk);
        reset = 0;
        repeat (4) @(negedge clk);
        if (ready !== 1'b1) $fatal(1, "ready must be high after reset");

        check_duty(8'h00, 0);
        check_duty(8'hff, 0);
        check_duty(8'h80, 0);
        check_duty(8'h40, 0);

        // A write in the middle of a carrier period must not disturb that period.
        publish(8'h20);
        @(negedge clk);
        wait (dut.carrier == 8'd0);
        high = 0;
        for (i = 0; i < 256; i = i + 1) begin
            @(negedge clk);
            if (i == 64) begin sample = 8'he0; sample_write = 1; end
            if (i == 65) sample_write = 0;
            if (dut.pwm) high = high + 1;
        end
        if (high !== 32) $fatal(1, "duty changed inside a carrier period: %0d", high);
        measure(high);
        if (high !== 224) $fatal(1, "next period should use the new sample: %0d", high);

        // Mute holds the midpoint.
        volume = 0;
        publish(8'hff);
        measure(high);
        if (high !== 128) $fatal(1, "mute must hold the midpoint: %0d", high);
        volume = 1;

        // ready is set once per sample period, and a publish clears it.
        publish(8'h80);
        if (ready !== 1'b0) $fatal(1, "publish must clear ready");
        cycles = 0;
        while (ready !== 1'b1 && cycles < 4000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        if (ready !== 1'b1) $fatal(1, "ready never came back");
        if (cycles < 2265 || cycles > 2270)
            $fatal(1, "sample period %0d cycles, expected ~2268", cycles);

        $display("PASS audio_mmio_test: handshake, 256-cycle duty hold, mute and 22050 Hz tick");
        $finish;
    end
endmodule
