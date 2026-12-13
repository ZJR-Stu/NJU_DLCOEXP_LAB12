`timescale 1ns/1ps
// Unit test for the RV32M extension: every multiply and divide variant, the
// divide-by-zero rules, signed overflow, and two divides back to back.
module rv32im_test;
    reg clock = 0;
    always #10 clock = ~clock; // 50 MHz, the same clock the CPU runs at on the board
    reg reset = 1;

    wire [31:0] imemaddr, imemdataout, dmemaddr, dmemdataout, dmemdatain;
    wire imemclk, dmemrdclk, dmemwrclk;
    wire [2:0] dmemop;
    wire dmemwe;

    rv32ip #(.SYNC_MEMORY_RESET(1)) dut(
        .clock(clock), .reset(reset),
        .imemaddr(imemaddr), .imemdataout(imemdataout), .imemclk(imemclk),
        .dmemaddr(dmemaddr), .dmemdataout(dmemdataout), .dmemdatain(dmemdatain),
        .dmemrdclk(dmemrdclk), .dmemwrclk(dmemwrclk), .dmemop(dmemop),
        .dmemwe(dmemwe), .dbgdata());

    // One-cycle synchronous read, the same latency lab12_memory provides.
    reg [31:0] imem [0:255];
    reg [31:0] dmem [0:255];
    reg [31:0] instr_q, data_q;
    always @(posedge clock) begin
        instr_q <= imem[imemaddr[9:2]];
        data_q <= dmem[dmemaddr[9:2]];
        if (dmemwe) dmem[dmemaddr[9:2]] <= dmemdatain;
    end
    assign imemdataout = instr_q;
    assign dmemdataout = data_q;

    function [31:0] rtype;
        input [6:0] f7;
        input [4:0] s2, s1, d;
        input [2:0] f3;
        input [6:0] op;
        begin rtype = {f7, s2, s1, f3, d, op}; end
    endfunction
    function [31:0] itype;
        input [11:0] imm;
        input [4:0] s1, d;
        input [2:0] f3;
        input [6:0] op;
        begin itype = {imm, s1, f3, d, op}; end
    endfunction
    function [31:0] utype;
        input [19:0] imm;
        input [4:0] d;
        input [6:0] op;
        begin utype = {imm, d, op}; end
    endfunction

    localparam [6:0] OP_IMM = 7'h13, OP = 7'h33, LUI = 7'h37;

    task check;
        input [4:0] regno;
        input [31:0] want;
        input [8*32-1:0] name;
        begin
            if (dut.myregfile.regs[regno] !== want)
                $fatal(1, "%0s: x%0d = %h, expected %h",
                       name, regno, dut.myregfile.regs[regno], want);
        end
    endtask

    integer cycles = 0;
    always @(negedge clock) cycles = cycles + 1;

    initial begin
        // x1 = 7, x2 = -3, x3 = 0x80000000, x4 = -1
        imem[0]  = itype(12'd7, 5'd0, 5'd1, 3'd0, OP_IMM);
        imem[1]  = itype(-12'd3, 5'd0, 5'd2, 3'd0, OP_IMM);
        imem[2]  = utype(20'h80000, 5'd3, LUI);
        imem[3]  = itype(-12'd1, 5'd0, 5'd4, 3'd0, OP_IMM);
        // multiply family: 7 * -3
        imem[4]  = rtype(7'h01, 5'd2, 5'd1, 5'd5, 3'd0, OP);  // mul
        imem[5]  = rtype(7'h01, 5'd2, 5'd1, 5'd6, 3'd1, OP);  // mulh
        imem[6]  = rtype(7'h01, 5'd2, 5'd1, 5'd7, 3'd2, OP);  // mulhsu
        imem[7]  = rtype(7'h01, 5'd2, 5'd1, 5'd8, 3'd3, OP);  // mulhu
        // divide family: 7 / -3
        imem[8]  = rtype(7'h01, 5'd2, 5'd1, 5'd9, 3'd4, OP);  // div
        imem[9]  = rtype(7'h01, 5'd2, 5'd1, 5'd10, 3'd5, OP); // divu
        imem[10] = rtype(7'h01, 5'd2, 5'd1, 5'd11, 3'd6, OP); // rem
        imem[11] = rtype(7'h01, 5'd2, 5'd1, 5'd12, 3'd7, OP); // remu
        // division by zero
        imem[12] = rtype(7'h01, 5'd0, 5'd1, 5'd13, 3'd4, OP); // div  x13, x1, x0
        imem[13] = rtype(7'h01, 5'd0, 5'd1, 5'd14, 3'd6, OP); // rem  x14, x1, x0
        imem[14] = rtype(7'h01, 5'd0, 5'd1, 5'd15, 3'd5, OP); // divu x15, x1, x0
        // signed overflow: 0x80000000 / -1
        imem[15] = rtype(7'h01, 5'd4, 5'd3, 5'd16, 3'd4, OP);
        imem[16] = rtype(7'h01, 5'd4, 5'd3, 5'd17, 3'd6, OP);
        // 0x80000000 * 0x80000000
        imem[17] = rtype(7'h01, 5'd3, 5'd3, 5'd18, 3'd0, OP); // mul
        imem[18] = rtype(7'h01, 5'd3, 5'd3, 5'd19, 3'd3, OP); // mulhu
        // back-to-back divides, exercises starting the next one right after DONE
        imem[19] = rtype(7'h01, 5'd2, 5'd1, 5'd20, 3'd4, OP);
        imem[20] = rtype(7'h01, 5'd2, 5'd1, 5'd21, 3'd4, OP);
        imem[21] = 32'h0000006f; // jal x0, 0: sentinel loop

        repeat (8) @(negedge clock);
        reset = 0;
        repeat (1200) @(negedge clock);

        if (dut.pc !== 32'd84) $fatal(1, "program did not reach the sentinel, pc=%h", dut.pc);
        if (cycles < 400) $fatal(1, "divides did not stall the pipeline: %0d cycles", cycles);

        check(5'd1, 32'h00000007, "setup x1");
        check(5'd2, 32'hfffffffd, "setup x2");
        check(5'd3, 32'h80000000, "setup x3");
        check(5'd5, 32'hffffffeb, "mul 7*-3");
        check(5'd6, 32'hffffffff, "mulh 7*-3");
        check(5'd7, 32'h00000006, "mulhsu 7*-3");
        check(5'd8, 32'h00000006, "mulhu 7*-3");
        check(5'd9, 32'hfffffffe, "div 7/-3");
        check(5'd10, 32'h00000000, "divu 7/-3");
        check(5'd11, 32'h00000001, "rem 7/-3");
        check(5'd12, 32'h00000007, "remu 7/-3");
        check(5'd13, 32'hffffffff, "div by zero");
        check(5'd14, 32'h00000007, "rem by zero");
        check(5'd15, 32'hffffffff, "divu by zero");
        check(5'd16, 32'h80000000, "div overflow");
        check(5'd17, 32'h00000000, "rem overflow");
        check(5'd18, 32'h00000000, "mul 0x80000000^2");
        check(5'd19, 32'h40000000, "mulhu 0x80000000^2");
        check(5'd20, 32'hfffffffe, "back-to-back div 1");
        check(5'd21, 32'hfffffffe, "back-to-back div 2");

        $display("PASS rv32im_test: RV32M mul/mulh/mulhsu/mulhu and div/divu/rem/remu");
        $finish;
    end
endmodule
