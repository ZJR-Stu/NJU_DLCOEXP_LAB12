`timescale 1ns / 1ps

module rv32ip #(
    parameter SYNC_MEMORY_RESET = 0
) (
    input         clock,
    input         reset,
    output [31:0] imemaddr,
    input  [31:0] imemdataout,
    output        imemclk,
    output [31:0] dmemaddr,
    input  [31:0] dmemdataout,
    output [31:0] dmemdatain,
    output        dmemrdclk,
    output        dmemwrclk,
    output [2:0]  dmemop,
    output        dmemwe,
    output [31:0] dbgdata);

    reg [31:0] pc;
    assign imemaddr = pc;
    assign dbgdata = pc;
    assign imemclk = clock;
    assign dmemrdclk = clock;
    assign dmemwrclk = ~clock;

    // IF/ID
    reg [31:0] instr, id_pc;
    wire [4:0] id_rs1 = instr[19:15];
    wire [4:0] id_rs2 = instr[24:20];
    wire [31:0] id_a, id_b, id_imm;
    wire [3:0] id_alu;
    wire [1:0] id_b_sel;
    wire [2:0] id_branch;
    wire id_pc_a, id_use_a, id_use_b, id_jump, id_jalr;
    wire id_reg_write, id_load, id_store, id_muldiv;

    // ID/EX
    reg [31:0] ex_pc, ex_a_saved, ex_b_saved, ex_imm;
    reg [4:0] ex_rs1, ex_rs2, ex_rd;
    reg [2:0] ex_funct3, ex_branch;
    reg [3:0] ex_alu;
    reg [1:0] ex_b_sel;
    reg ex_pc_a, ex_use_a, ex_use_b, ex_jump, ex_jalr;
    reg ex_reg_write, ex_load, ex_store;
    reg ex_muldiv;

    // EX/MEM
    reg [31:0] mem_result, mem_store_data;
    reg [4:0] mem_rd;
    reg [2:0] mem_op;
    reg mem_reg_write, mem_load, mem_store;
    assign dmemaddr = mem_result;
    assign dmemdatain = mem_store_data;
    assign dmemop = mem_op;
    assign dmemwe = mem_store && !reset;

    // MEM/WB
    reg [31:0] wb_value;
    reg [4:0] wb_rd;
    reg wb_reg_write;

    rv32ip_regfile myregfile (
        .clock(clock), .reset(reset), .rs1(id_rs1), .rs2(id_rs2), .rd(wb_rd),
        .we(wb_reg_write), .wd(wb_value), .a(id_a), .b(id_b)
    );
    rv32ip_decode decoder (
        .instr(instr), .imm(id_imm), .alu(id_alu),
        .pc_a(id_pc_a), .b_sel(id_b_sel), .use_a(id_use_a), .use_b(id_use_b),
        .branch(id_branch), .jump(id_jump), .jalr(id_jalr),
        .reg_write(id_reg_write), .load(id_load), .store(id_store), .muldiv(id_muldiv)
    );

    wire mem_match_a = ex_use_a && mem_reg_write && mem_rd != 0 && mem_rd == ex_rs1;
    wire mem_match_b = ex_use_b && mem_reg_write && mem_rd != 0 && mem_rd == ex_rs2;
    wire wb_match_a = ex_use_a && wb_reg_write && wb_rd != 0 && wb_rd == ex_rs1;
    wire wb_match_b = ex_use_b && wb_reg_write && wb_rd != 0 && wb_rd == ex_rs2;
    wire load_stall = mem_load && (mem_match_a || mem_match_b);
    wire [31:0] ex_a = (mem_match_a && !mem_load) ? mem_result :
                       wb_match_a ? wb_value : ex_a_saved;
    wire [31:0] ex_b = (mem_match_b && !mem_load) ? mem_result :
                       wb_match_b ? wb_value : ex_b_saved;
    wire [31:0] alu_a = ex_pc_a ? ex_pc : ex_a;
    wire [31:0] alu_b = ex_b_sel == 2'd2 ? 32'd4 :
                        ex_b_sel == 2'd1 ? ex_imm : ex_b;
    wire [31:0] alu_result;
    rv32ip_alu alu (.a(alu_a), .b(alu_b), .ctrl(ex_alu), .result(alu_result));

    // RV32M: one 32x32 multiplier mapped to the DSP slices, plus a 32-step divider.
    // The signed, mixed and unsigned high halves all fall out of the one unsigned
    // product, because signed(a)*signed(b) = a*b - (a<0 ? 2^32*b : 0) - (b<0 ? 2^32*a : 0)
    // and signed(a)*unsigned(b) = a*b - (a<0 ? 2^32*b : 0).
    (* use_dsp = "yes" *) wire [63:0] mul_product = ex_a * ex_b;
    wire [31:0] mul_result =
        ex_funct3 == 3'd0 ? mul_product[31:0] :
        ex_funct3 == 3'd3 ? mul_product[63:32] :
        ex_funct3 == 3'd2 ? mul_product[63:32] - (ex_a[31] ? ex_b : 32'd0) :
                            mul_product[63:32] - (ex_a[31] ? ex_b : 32'd0)
                                             - (ex_b[31] ? ex_a : 32'd0);

    localparam [1:0] DIV_IDLE = 2'd0, DIV_RUN = 2'd1, DIV_DONE = 2'd2;
    reg [1:0] div_state;
    reg [31:0] div_quot, div_divisor, div_dividend;
    reg [32:0] div_rem;
    reg [5:0] div_count;
    reg [31:0] div_result;
    reg div_zero, div_is_rem, div_is_signed, div_sign_q;

    wire ex_is_div = ex_muldiv && ex_funct3[2];
    wire div_stall = ex_is_div && div_state != DIV_DONE;
    wire ex_div_signed = !ex_funct3[0];
    wire [31:0] ex_abs_a = ex_div_signed && ex_a[31] ? (~ex_a + 1'b1) : ex_a;
    wire [31:0] ex_abs_b = ex_div_signed && ex_b[31] ? (~ex_b + 1'b1) : ex_b;

    // One restoring-division step per cycle while the pipeline is held.
    wire [32:0] div_shift = {div_rem[31:0], div_quot[31]};
    wire div_ge = div_shift >= {1'b0, div_divisor};
    wire [32:0] div_rem_next = div_ge ? div_shift - {1'b0, div_divisor} : div_shift;
    wire [31:0] div_quot_next = {div_quot[30:0], div_ge};
    wire [31:0] div_quot_final = div_zero ? 32'hffffffff :
                                 div_is_signed && div_sign_q ? ~div_quot_next + 1'b1 : div_quot_next;
    wire [31:0] div_rem_final = div_zero ? div_dividend :
                                div_is_signed && div_dividend[31] ? ~div_rem_next + 1'b1 : div_rem_next;

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            div_state <= DIV_IDLE;
            div_quot <= 32'd0;
            div_divisor <= 32'd0;
            div_dividend <= 32'd0;
            div_rem <= 33'd0;
            div_count <= 6'd0;
            div_result <= 32'd0;
            div_zero <= 1'b0;
            div_is_rem <= 1'b0;
            div_is_signed <= 1'b0;
            div_sign_q <= 1'b0;
        end else case (div_state)
            DIV_IDLE: if (ex_is_div && !load_stall) begin
                div_quot <= ex_abs_a;
                div_divisor <= ex_abs_b;
                div_dividend <= ex_a;
                div_rem <= 33'd0;
                div_count <= 6'd32;
                div_zero <= ex_b == 32'd0;
                div_is_rem <= ex_funct3[1];
                div_is_signed <= ex_div_signed;
                div_sign_q <= ex_a[31] ^ ex_b[31];
                div_state <= DIV_RUN;
            end
            DIV_RUN: begin
                div_rem <= div_rem_next;
                div_quot <= div_quot_next;
                div_count <= div_count - 6'd1;
                if (div_count == 6'd1) begin
                    div_result <= div_is_rem ? div_rem_final : div_quot_final;
                    div_state <= DIV_DONE;
                end
            end
            default: div_state <= DIV_IDLE;
        endcase
    end

    wire [31:0] ex_result = ex_muldiv ? (ex_funct3[2] ? div_result : mul_result) : alu_result;
    wire stall = load_stall || div_stall;

    reg branch_taken;
    always @* begin
        case (ex_branch)
            3'd1: branch_taken = ex_a == ex_b;
            3'd2: branch_taken = ex_a != ex_b;
            3'd3: branch_taken = $signed(ex_a) < $signed(ex_b);
            3'd4: branch_taken = $signed(ex_a) >= $signed(ex_b);
            3'd5: branch_taken = ex_a < ex_b;
            3'd6: branch_taken = ex_a >= ex_b;
            default: branch_taken = 1'b0;
        endcase
    end
    wire redirect = ex_jump || branch_taken;
    wire [31:0] target = ex_jalr ? (ex_a + ex_imm) & 32'hfffffffe : ex_pc + ex_imm;

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            id_pc <= 0;
            instr <= 0;
        end else if (!stall) begin
            id_pc <= redirect ? 32'b0 : pc;
            instr <= redirect ? 32'b0 : imemdataout;
        end
    end

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            ex_use_a <= 0;
            ex_use_b <= 0;
            ex_branch <= 0;
            ex_jump <= 0;
            ex_reg_write <= 0;
            ex_load <= 0;
            ex_store <= 0;
            ex_muldiv <= 0;
        end else if (stall) begin
            if (load_stall) begin
                if (wb_match_a) ex_a_saved <= wb_value;
                if (wb_match_b) ex_b_saved <= wb_value;
            end
        end else begin
            ex_use_a <= id_use_a && !redirect;
            ex_use_b <= id_use_b && !redirect;
            ex_branch <= redirect ? 3'b0 : id_branch;
            ex_jump <= id_jump && !redirect;
            ex_reg_write <= id_reg_write && !redirect;
            ex_load <= id_load && !redirect;
            ex_store <= id_store && !redirect;
            ex_pc <= id_pc;
            ex_a_saved <= id_a;
            ex_b_saved <= id_b;
            ex_imm <= id_imm;
            ex_rs1 <= id_rs1;
            ex_rs2 <= id_rs2;
            ex_rd <= instr[11:7];
            ex_funct3 <= instr[14:12];
            ex_alu <= id_alu;
            ex_pc_a <= id_pc_a;
            ex_b_sel <= id_b_sel;
            ex_jalr <= id_jalr;
            ex_muldiv <= id_muldiv && !redirect;
        end
    end

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            mem_reg_write <= 0;
            mem_load <= 0;
            wb_reg_write <= 0;
        end else begin
            mem_reg_write <= ex_reg_write && !stall;
            mem_load <= ex_load && !stall;
            mem_rd <= ex_rd;
            mem_result <= ex_result;
            mem_store_data <= ex_b;
            mem_op <= (ex_load || ex_store) && !stall ? ex_funct3 : 3'b010;
            wb_reg_write <= mem_reg_write;
            wb_rd <= mem_rd;
            wb_value <= mem_load ? dmemdataout : mem_result;
        end
    end

    generate
        if (SYNC_MEMORY_RESET) begin : sync_memory_reset
            always @(negedge clock) begin
                if (reset) begin
                    pc <= 0;
                    mem_store <= 0;
                end else begin
                    if (!stall) pc <= redirect ? target : pc + 32'd4;
                    mem_store <= ex_store && !stall;
                end
            end
        end else begin : async_memory_reset
            always @(negedge clock or posedge reset) begin
                if (reset) begin
                    pc <= 0;
                    mem_store <= 0;
                end else begin
                    if (!stall) pc <= redirect ? target : pc + 32'd4;
                    mem_store <= ex_store && !stall;
                end
            end
        end
    endgenerate
endmodule

module rv32ip_regfile (
    input clock, reset,
    input [4:0] rs1, rs2, rd,
    input we,
    input [31:0] wd,
    output [31:0] a, b
);
    reg [31:0] regs [31:0];
    integer i;
    assign a = rs1 == 0 ? 32'b0 : regs[rs1];
    assign b = rs2 == 0 ? 32'b0 : regs[rs2];
    // WB writes on the rising edge so ID sees the result this same cycle.
    always @(posedge clock or posedge reset) begin
        if (reset)
            for (i = 0; i < 32; i = i + 1) regs[i] <= 0;
        else if (we && rd != 0)
            regs[rd] <= wd;
    end
endmodule

module rv32ip_decode (
    input [31:0] instr,
    output reg [31:0] imm,
    output reg [3:0] alu,
    output reg pc_a,
    output reg [1:0] b_sel,
    output reg use_a, use_b,
    output reg [2:0] branch,
    output reg jump, jalr,
    output reg reg_write, load, store, muldiv
);
    wire [2:0] funct3 = instr[14:12];
    wire [6:0] funct7 = instr[31:25];
    wire [31:0] imm_i = {{20{instr[31]}}, instr[31:20]};
    wire [31:0] imm_s = {{20{instr[31]}}, instr[31:25], instr[11:7]};
    wire [31:0] imm_b = {{20{instr[31]}}, instr[7], instr[30:25], instr[11:8], 1'b0};
    wire [31:0] imm_u = {instr[31:12], 12'b0};
    wire [31:0] imm_j = {{12{instr[31]}}, instr[19:12], instr[20], instr[30:21], 1'b0};

    always @* begin
        imm = 0;
        alu = 0;
        pc_a = 0;
        b_sel = 0;
        use_a = 0;
        use_b = 0;
        branch = 0;
        jump = 0;
        jalr = 0;
        reg_write = 0;
        load = 0;
        store = 0;
        muldiv = 0;
        case (instr[6:0])
            7'h37, 7'h17: begin // LUI, AUIPC
                imm = imm_u;
                b_sel = 1;
                pc_a = instr[6:0] == 7'h17;
                alu = pc_a ? 4'h0 : 4'h3;
                reg_write = 1;
            end
            7'h13: begin // OP-IMM
                imm = imm_i;
                b_sel = 1;
                alu = {1'b0, funct3};
                if (funct3 == 3'd3) alu = 4'ha; // SLTIU
                if (funct3 == 3'd5 && funct7 == 7'h20) alu = 4'hd; // SRAI
                reg_write = (funct3 != 3'd1 && funct3 != 3'd5) ||
                            funct7 == 0 || (funct3 == 3'd5 && funct7 == 7'h20);
                use_a = reg_write;
            end
            7'h33: begin // OP
                if (funct7 == 7'h01) begin // RV32M
                    muldiv = 1;
                    reg_write = 1;
                    use_a = 1;
                    use_b = 1;
                end else begin
                    alu = {1'b0, funct3};
                    if (funct3 == 3'd3) alu = 4'ha; // SLTU
                    if (funct7 == 7'h20) alu = {1'b1, funct3}; // SUB, SRA
                    reg_write = funct7 == 0 ||
                               (funct7 == 7'h20 && (funct3 == 0 || funct3 == 5));
                    use_a = reg_write;
                    use_b = reg_write;
                end
            end
            7'h6f, 7'h67: begin // JAL, JALR
                jalr = instr[6:0] == 7'h67;
                jump = !jalr || funct3 == 0;
                imm = jalr ? imm_i : imm_j;
                pc_a = 1;
                b_sel = 2;
                use_a = jump && jalr;
                reg_write = jump;
            end
            7'h63: begin // conditional branch
                imm = imm_b;
                case (funct3)
                    3'b000: branch = 1;
                    3'b001: branch = 2;
                    3'b100: branch = 3;
                    3'b101: branch = 4;
                    3'b110: branch = 5;
                    3'b111: branch = 6;
                    default: branch = 0;
                endcase
                use_a = branch != 0;
                use_b = branch != 0;
            end
            7'h03: begin // LOAD
                imm = imm_i;
                b_sel = 1;
                load = funct3 <= 2 || funct3 == 4 || funct3 == 5;
                use_a = load;
                reg_write = load;
            end
            7'h23: begin // STORE
                imm = imm_s;
                b_sel = 1;
                store = funct3 <= 2;
                use_a = store;
                use_b = store;
            end
            default: begin end
        endcase
    end
endmodule

module rv32ip_alu (
    input [31:0] a, b,
    input [3:0] ctrl,
    output reg [31:0] result
);
    always @* begin
        case (ctrl)
            4'h0: result = a + b;
            4'h1: result = a << b[4:0];
            4'h2: result = {31'b0, ($signed(a) < $signed(b))};
            4'h3: result = b;
            4'h4: result = a ^ b;
            4'h5: result = a >> b[4:0];
            4'h6: result = a | b;
            4'h7: result = a & b;
            4'h8: result = a - b;
            4'ha: result = {31'b0, (a < b)};
            4'hd: result = $signed(a) >>> b[4:0];
            default: result = 32'b0;
        endcase
    end
endmodule
