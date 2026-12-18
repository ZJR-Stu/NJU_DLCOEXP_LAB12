`timescale 1ns/1ps
// RTL smoke test: terminal -> audio HOME -> synth -> bank -> Ctrl+C back to
// terminal -> time -> audio -> HOME quit -> terminal -> audio -> player -> Ctrl+C.
// Full-song/progress/parameter coverage is in the x86 host model test; this bench
// exercises real PS/2 make/extended/Esc/Ctrl+C codes, VGA cells and audio MMIO.
module audio_top_test;
    reg clk100 = 0;
    reg [1:0] sw = 2'b01;
    always #5 clk100 = ~clk100;
    wire ps2_clk, ps2_data, led, hs, vs, pwm, sd;
    wire [3:0] r, g, b;
    ps2_keyboard_model #(.kbd_clk_period(2000)) keys(ps2_clk, ps2_data);
    lab12_top #(.TIMER_HZ(4000)) dut(
        .CLK100MHZ(clk100), .SW(sw), .PS2_CLK(ps2_clk), .PS2_DATA(ps2_data),
        .LED(led), .VGA_R(r), .VGA_G(g), .VGA_B(b), .VGA_HS(hs), .VGA_VS(vs),
        .AUD_PWM(pwm), .AUD_SD(sd));

    function [7:0] app_char;
        input integer arow, col;
        integer phys;
        reg [31:0] word_data;
        begin
            phys = arow == 0 ? 127 : arow - 1;
            word_data = dut.screen.cells[phys * 64 + col / 2];
            app_char = col % 2 ? word_data[23:16] : word_data[7:0];
        end
    endfunction
    function integer slen;
        input [8*80-1:0] s;
        begin
            slen = 0;
            while (s != 0) begin slen = slen + 1; s = s >> 8; end
        end
    endfunction
    function integer at;
        input integer arow, col;
        input [8*80-1:0] s;
        integer i, n;
        begin
            n = slen(s);
            at = 1;
            for (i = 0; i < n; i = i + 1)
                if (app_char(arow, col+i) !== ((s >> (8*(n-1-i))) & 8'hff)) at = 0;
        end
    endfunction
    function integer has;
        input integer arow;
        input [8*80-1:0] s;
        integer c, hit;
        begin
            has = 0;
            for (c = 0; c + slen(s) <= 70; c = c + 1)
                if (at(arow, c, s)) has = 1;
        end
    endfunction
    task wait_has;
        input integer arow, limit;
        input [8*80-1:0] s;
        integer waited;
        begin
            waited = 0;
            while (!has(arow, s) && waited < limit) begin
                @(negedge dut.clk);
                waited = waited + 1;
            end
            if (!has(arow, s)) begin
                $display("TIMEOUT row=%0d wanted=%0s", arow, s);
                $fatal(1, "wait_has timeout");
            end
        end
    endtask
    task wait_cell;
        input integer arow, col, limit;
        input [7:0] value;
        integer waited;
        begin
            waited = 0;
            while (app_char(arow, col) !== value && waited < limit) begin
                @(negedge dut.clk);
                waited = waited + 1;
            end
            if (app_char(arow, col) !== value)
                $fatal(1, "wait_cell timeout row=%0d col=%0d", arow, col);
        end
    endtask
    task wait_nonmid;
        input integer limit;
        integer waited;
        begin
            waited = 0;
            while (dut.audio.pending === 8'h80 && waited < limit) begin
                @(negedge dut.clk);
                waited = waited + 1;
            end
            if (dut.audio.pending === 8'h80) $fatal(1, "engine did not publish sound");
        end
    endtask
    task wait_mid;
        input integer limit;
        integer waited;
        begin
            waited = 0;
            while (dut.audio.pending !== 8'h80 && waited < limit) begin
                @(negedge dut.clk);
                waited = waited + 1;
            end
            if (dut.audio.pending !== 8'h80) $fatal(1, "engine did not return to silence");
        end
    endtask
    function [7:0] scan;
        input [7:0] ch;
        begin
            case (ch)
                "a": scan='h1c; "b": scan='h32; "c": scan='h21; "d": scan='h23;
                "e": scan='h24; "f": scan='h2b; "g": scan='h34; "h": scan='h33;
                "i": scan='h43; "j": scan='h3b; "k": scan='h42; "l": scan='h4b;
                "m": scan='h3a; "n": scan='h31; "o": scan='h44; "p": scan='h4d;
                "q": scan='h15; "r": scan='h2d; "s": scan='h1b; "t": scan='h2c;
                "u": scan='h3c; "v": scan='h2a; "w": scan='h1d; "x": scan='h22;
                "y": scan='h35; "z": scan='h1a; " ": scan='h29; "-": scan='h4e;
                "0": scan='h45; "1": scan='h16; "2": scan='h1e; "3": scan='h26;
                "4": scan='h25; "5": scan='h2e; "6": scan='h36; "7": scan='h3d;
                "8": scan='h3e; "9": scan='h46;
                default: scan=0;
            endcase
        end
    endfunction
    task type_text;
        input [8*80-1:0] s;
        integer i;
        reg [7:0] code;
        begin
            for (i = slen(s)-1; i >= 0; i = i - 1) begin
                code = scan(s >> (8*i));
                if (!code) $fatal(1,"unsupported test key");
                keys.kbd_sendcode(code);
            end
        end
    endtask
    task enter; begin keys.kbd_sendcode(8'h5a); end endtask
    task ctrl_c; begin
        keys.kbd_sendcode(8'h14); // left Ctrl make
        keys.kbd_sendcode(8'h21); // c make while Ctrl held -> 0x03
        keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(8'h21);
        keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(8'h14);
    end endtask
    task arrow_up; begin
        keys.kbd_sendcode(8'he0); keys.kbd_sendcode(8'h75);
        keys.kbd_sendcode(8'he0); keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(8'h75);
    end endtask
    task esc; begin
        keys.kbd_sendcode(8'h76);
        keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(8'h76);
    end endtask

    initial begin
        #400 sw[0] = 0;
        wait_has(1, 4000000, "> ");
        type_text("audio"); enter;
        // app row 0 is VGA title row 127; app rows 1..29 are RAM body rows 0..28.
        wait_has(24, 6000000, "CMDS: play | synth");
        wait_has(2, 6000000, "R E A L - T I M E   A U D I O");
        wait_has(27, 6000000, "audio>");
        if (dut.audio.pending !== 8'h80) $fatal(1, "HOME is not outputting midpoint silence");
        if (app_char(0, 0) !== 8'h2b || app_char(0, 69) !== 8'h2b)
            $fatal(1, "HOME 70-column top border missing");

        type_text("synth"); enter;
        wait_has(1, 6000000, "SYNTH / FX");
        wait_has(25, 6000000, "CMDS: set/adjust <p> <v>");
        wait_has(7, 6000000, "delay_ms");
        wait_nonmid(2000000);

        type_text("view bank"); enter;
        wait_has(1, 6000000, "SYNTH / BANK");
        wait_has(6, 6000000, "square-lead");
        wait_cell(21, 2, 4000000, ">");
        wait_cell(21, 7, 4000000, "*");
        arrow_up;
        wait_cell(20, 2, 4000000, ">");
        // Up only moves '>'; the sounding selection '*' stays on entry 18 until Enter.
        wait_cell(21, 7, 4000000, "*");
        esc;
        wait_has(1, 6000000, "SYNTH / FX");

        type_text("set vol 100"); enter;
        wait_has(28, 6000000, "OK: vol 150 -> 100 (next note)");
        wait_has(1, 6000000, "SYNTH / WAVE");
        wait_has(8, 6000000, "100");
        ctrl_c;
        // app row 0 is the physical title row 127; audio exit re-initializes terminal row 0.
        wait_has(0, 6000000, "terminal");
        wait_has(1, 6000000, "> ");
        wait_mid(2000000);

        // The clean terminal works in the same session; a second entry can quit.
        type_text("time"); enter;
        wait_has(2, 6000000, "Uptime:");
        wait_has(3, 6000000, "> ");
        type_text("audio"); enter;
        wait_has(24, 6000000, "CMDS: play | synth");
        type_text("quit"); enter;
        wait_has(0, 6000000, "terminal");
        wait_has(1, 6000000, "> ");
        wait_mid(2000000);

        type_text("audio"); enter;
        wait_has(24, 6000000, "CMDS: play | synth");
        type_text("play"); enter;
        wait_has(2, 6000000, "AUDIO / PLAYER");
        wait_has(15, 6000000, "Brainiac Maniac");
        wait_nonmid(2000000);
        ctrl_c;
        wait_has(0, 6000000, "terminal");
        wait_has(1, 6000000, "> ");
        wait_mid(6000000);
        $display("PASS audio_top_test: Ctrl+C/quit restore clean terminal and re-enter audio, synth/bank/player smoke");
        $finish;
    end
    initial #300000000 $fatal(1, "audio_top_test global timeout");
endmodule
