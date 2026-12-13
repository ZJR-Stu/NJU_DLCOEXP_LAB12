`timescale 1ns/1ps
module lab12_top_test;
    reg clk100 = 0;
    reg [1:0] sw = 2'b01; // SW[0] holds reset, SW[1] is the audio volume switch
    always #5 clk100 = ~clk100;
    wire ps2_clk, ps2_data, led, hs, vs;
    wire [3:0] r, g, b;
    localparam SECOND_TICKS = 4000;
    ps2_keyboard_model #(.kbd_clk_period(2000)) keys(ps2_clk, ps2_data);
    lab12_top #(.TIMER_HZ(SECOND_TICKS)) dut(
        .CLK100MHZ(clk100), .SW(sw), .PS2_CLK(ps2_clk), .PS2_DATA(ps2_data),
        .LED(led), .VGA_R(r), .VGA_G(g), .VGA_B(b), .VGA_HS(hs), .VGA_VS(vs));

    integer prompt_line = 0;
    function [15:0] screen_cell;
        input integer row, col;
        reg [31:0] word_data;
        begin
            word_data = dut.screen.cells[row * 64 + col / 2];
            screen_cell = col % 2 ? word_data[31:16] : word_data[15:0];
        end
    endfunction
    function integer length;
        input [8*80-1:0] s;
        begin
            length = 0;
            while (s != 0) begin length = length + 1; s = s >> 8; end
        end
    endfunction
    task expect_text;
        input integer row, col, style;
        input [8*80-1:0] s;
        integer i, n;
        reg [15:0] want;
        begin
            n = length(s);
            for (i = 0; i < n; i = i + 1) begin
                want = (style << 8) | (8'hff & (s >> (8*(n-1-i))));
                if (screen_cell(row, col+i) !== want)
                    $fatal(1, "cell row=%0d col=%0d got=%h expected=%h pc=%h",
                           row, col+i, screen_cell(row,col+i), want, dut.pc);
            end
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
                default: scan = 0;
            endcase
        end
    endfunction
    task type_text;
        input [8*80-1:0] s;
        integer i;
        reg [7:0] code;
        begin
            for (i = length(s)-1; i >= 0; i = i-1) begin
                code = scan(s >> (8*i));
                if (!code) $fatal(1,"unsupported test key");
                keys.kbd_sendcode(code);
            end
        end
    endtask
    task await_prompt;
        integer first_expected;
        begin
            first_expected = prompt_line >= 29 ? (prompt_line-28) %127 : 0;
            wait(dut.screen.cursor === (16'h8000 + (prompt_line %127)*128 + 3)
                 && dut.screen.first_row === first_expected[6:0]);
            @(negedge dut.clk);
            expect_text(prompt_line %127, 1, 1, "> ");
        end
    endtask
    task page_key;
        input [7:0] code;
        begin
            keys.kbd_sendcode(8'he0); keys.kbd_sendcode(code);
            keys.kbd_sendcode(8'he0); keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(code);
        end
    endtask
    task enter;
        input integer result_lines;
        begin
            keys.kbd_sendcode(8'h5a);
            prompt_line = prompt_line + 1 + result_lines;
            await_prompt;
        end
    endtask
    task command;
        input [8*80-1:0] cmd, reply;
        input integer style;
        begin
            type_text(cmd);
            enter(1);
            expect_text((prompt_line-1) %127, 1, style, reply);
        end
    endtask

    reg [31:0] sampled_seconds;
    always @(posedge dut.clk)
        if (!dut.reset && dut.cpu.mem_load && dut.address == 32'h00400000)
            sampled_seconds <= dut.seconds;
    integer previous_seconds = -1;
    task test_time;
        reg [8*80-1:0] text_value;
        begin
            type_text("time"); enter(1);
            $sformat(text_value, "Uptime: %0d s", sampled_seconds);
            expect_text((prompt_line-1) %127, 1, 2, text_value);
            if ($signed(sampled_seconds) <= previous_seconds) $fatal(1,"timer not advancing");
            previous_seconds = sampled_seconds;
        end
    endtask

    // Sample the actual VGA pins after the two scanout pipeline stages, on the pixel clock.
    reg [9:0] x_d, x_q, y_d, y_q;
    reg visible_d, visible_q;
    always @(posedge dut.pclk) begin
        x_d <= dut.x; x_q <= x_d;
        y_d <= dut.y; y_q <= y_d;
        visible_d <= dut.valid; visible_q <= visible_d;
    end
    task capture_frame;
        integer fp, pixels;
        reg [8:0] title_row;
        reg [11:0] expected;
        begin
            fp = $fopen("terminal_rgb.hex", "w");
            if (!fp) $fatal(1,"cannot create VGA capture");
            pixels = 0;
            title_row = 9'h018; // glyph 't', fifth row, least-significant bit at left
            wait(visible_q && x_q == 0 && y_q == 0);
            while (pixels < 640*480) begin
                @(negedge dut.pclk);
                if (visible_q) begin
                    if (x_q != pixels % 640 || y_q != pixels / 640)
                        $fatal(1,"scanout order at pixel %0d",pixels);
                    if (y_q == 4 && x_q >= 14 && x_q < 23) begin
                        expected = title_row[x_q-14] ? 12'heff : 12'h245;
                        if ({r,g,b} !== expected) $fatal(1,"title glyph pixel %0d",x_q);
                    end
                    if ((^{r,g,b}) === 1'bx) $fatal(1,"undefined active pixel");
                    if ({hs,vs} !== 2'b11) $fatal(1,"sync during active pixel");
                    $fdisplay(fp,"%03x",{r,g,b});
                    pixels = pixels+1;
                end
            end
            $fclose(fp);
        end
    endtask

    integer i;
    initial begin
        #400 sw[0] = 0;
        await_prompt;
        expect_text(127,1,4,"terminal ");
        keys.kbd_sendcode(8'h66); // empty-line backspace preserves the prompt
        type_text("hellx");
        keys.kbd_sendcode(8'h66);
        type_text("o");
        keys.kbd_sendcode(8'hf0); keys.kbd_sendcode(8'h44); // break must not echo again
        enter(1);
        expect_text(0,3,0,"hello"); expect_text(1,1,2,"Hello World!");
        test_time;
        command("fib 10","55",2);
        type_text("help"); enter(5);
        expect_text((prompt_line-5)%127,1,2,"Available commands:");
        expect_text((prompt_line-4)%127,1,2,"  help     Show this command list");
        expect_text((prompt_line-3)%127,1,2,"  hello    Print a greeting");
        expect_text((prompt_line-2)%127,1,2,"  time     Show uptime in seconds");
        expect_text((prompt_line-1)%127,1,2,"  fib N    Print Fibonacci number N (0..47)");
        capture_frame;
        command("help extra","Usage: help",3);
        $display("PASS keyboard editing, hello, time, fib 10, VGA frame and glyph");
        test_time;
        command("fib 0","0",2); command("fib 1","1",2);
        command("  fib  47  ","2971215073",2);
        command("fib 48","Usage: fib n (0..47)",3);
        command("fib -1","Usage: fib n (0..47)",3);
        command("fib","Usage: fib n (0..47)",3);
        command("xyz","Unknown Command",3);
        // Queue the second command while the CPU is still printing the first reply.
        type_text("hello"); keys.kbd_sendcode(8'h5a);
        type_text("fib 2"); keys.kbd_sendcode(8'h5a);
        prompt_line = prompt_line + 4;
        await_prompt;
        expect_text((prompt_line-3)%127,1,2,"Hello World!");
        expect_text((prompt_line-1)%127,1,2,"1");
        for (i=0;i<66;i=i+1) keys.kbd_sendcode(scan("x"));
        wait(dut.screen.cursor == (16'h8000 + ((prompt_line+1)%127)*128 + 1));
        keys.kbd_sendcode(8'h66);
        wait(dut.screen.cursor == (16'h8000 + (prompt_line%127)*128 + 68));
        expect_text(prompt_line%127,67,0,"x ");
        enter(1); expect_text((prompt_line-1)%127,1,3,"Unknown Command");
        for (i=0;i<33;i=i+1) enter(0);
        command("hello","Hello World!",2);
        expect_text(prompt_line%127,3,0,"    ");
        expect_text(127,1,4,"terminal ");
        // 127 accepted characters occupy 66 cells on this row and 61 on the next.
        for (i=0;i<130;i=i+1) keys.kbd_sendcode(scan("x"));
        wait(!dut.keyboard.scan_ready && !dut.key_ready);
        repeat (800) @(posedge dut.clk);
        if (dut.screen.cursor !== (16'h8000 + ((prompt_line+1)%127)*128 + 62))
            $fatal(1,"command buffer boundary: cursor=%h line=%0d",dut.screen.cursor,prompt_line);
        expect_text((prompt_line+1)%127,61,0,"x ");
        prompt_line = prompt_line + 1;
        enter(1); expect_text((prompt_line-1)%127,1,3,"Unknown Command");
        // Place a known result at the oldest retained row after the ring wraps.
        command("hello","Hello World!",2);
        for (i=0; i<125; i=i+1) enter(0);
        type_text("he");
        page_key(8'h7d);
        wait(dut.screen.first_row == (prompt_line-28-29)%127 && dut.screen.cursor[14]);
        page_key(8'h7d); page_key(8'h7d); page_key(8'h7d); page_key(8'h7d);
        wait(dut.screen.first_row == (prompt_line-126)%127);
        expect_text((prompt_line-126)%127,1,2,"Hello World!");
        page_key(8'h7a);
        wait(dut.screen.first_row == (prompt_line-126+29)%127);
        type_text("llo"); enter(1);
        expect_text((prompt_line-1)%127,1,2,"Hello World!");
        page_key(8'h7d); page_key(8'h7a); page_key(8'h7a);
        await_prompt;
        sw[0] = 1; repeat (12) @(posedge dut.clk); sw[0] = 0;
        prompt_line = 0; await_prompt;
        expect_text(0,3,0,"    ");
        command("fib 10","55",2);
        $display("PASS lab12_top_test: timer, boundary arguments, unknown command, wrap, scroll and warm reset");
        $finish;
    end
    initial #90000000 $fatal(1,"timeout pc=%h cursor=%h line=%0d first=%0d",
                             dut.pc, dut.screen.cursor, prompt_line, dut.screen.first_row);
endmodule
