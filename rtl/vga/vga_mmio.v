`timescale 1ns/1ps
module vga_mmio(
    input wire clk, pclk, pclk_reset,
    input wire valid,
    input wire [9:0] x, y,
    input wire screen_write,
    input wire [6:0] first_row,
    input wire [15:0] cursor,
    input wire [14:0] address,
    input wire [31:0] aligned,
    input wire [3:0] lanes,
    output wire [11:0] rgb
);
    // Two 16-bit cells per word; each cell holds an ASCII byte and a style byte.
    // The CPU writes at clk while the scanout reads at pclk: a true dual-port block RAM.
    (* ram_style = "block" *) reg [31:0] cells [0:8191];
    reg [23:0] blink;
    always @(posedge pclk) begin
        if (pclk_reset) blink <= 0;
        else blink <= blink + 1'b1;
    end
    integer i;
    always @(posedge clk)
        for (i = 0; i < 4; i = i + 1)
            if (screen_write && lanes[i]) cells[address[14:2]][8*i +: 8] <= aligned[8*i +: 8];

    // 70 columns of 9x16 glyphs, centred between five-pixel side margins.
    wire inside_cells = valid && x >= 5 && x < 635;
    reg [6:0] col;
    reg [3:0] dot;
    always @(posedge pclk) begin
        if (pclk_reset || !inside_cells) begin col <= 0; dot <= 0; end
        else if (dot == 8) begin col <= col + 1'b1; dot <= 0; end
        else dot <= dot + 1'b1;
    end
    wire [4:0] line = y[8:4];
    wire [7:0] sum = {1'b0,first_row} + {1'b0,line} - 1'b1;
    wire [6:0] physical = line == 0 ? 7'd127 :
                          sum >= 127 ? sum - 8'd127 : sum;
    reg [31:0] pair;
    reg odd, inside_d, inside_q, cursor_d, cursor_q, enabled_d, enabled_q;
    reg [3:0] row_d, dot_d, dot_q;
    reg [4:0] line_d, line_q;
    reg [2:0] style_q;
    wire [15:0] cell_data = odd ? pair[31:16] : pair[15:0];
    wire [8:0] glyph;
    font_rom font(.clk(pclk), .addr({cell_data[7:0],row_d}), .glyph(glyph));
    always @(posedge pclk) begin
        pair <= cells[{physical,col[6:1]}];
        odd <= col[0];
        row_d <= y[3:0];
        dot_d <= dot; dot_q <= dot_d;
        line_d <= line; line_q <= line_d;
        inside_d <= inside_cells; inside_q <= inside_d;
        enabled_d <= cursor[15]; enabled_q <= enabled_d;
        style_q <= cell_data[10:8];
        cursor_d <= !cursor[14] && !blink[23] && {physical,col} == cursor[13:0] && y[3:0] >= 14;
        cursor_q <= cursor_d;
    end

    localparam BG = 12'h112, HEADER_BG = 12'h245;
    reg [11:0] ink;
    always @* begin
        case (style_q)
            1: ink = 12'h5ec; // prompt
            2: ink = 12'haec; // result
            3: ink = 12'hfa8; // error
            4: ink = 12'heff; // title
            default: ink = 12'hdee;
        endcase
    end
    wire [11:0] paper = line_q == 0 ? HEADER_BG : BG;
    assign rgb = !enabled_q ? BG : inside_q && cursor_q ? 12'h5ec :
                 inside_q && glyph[dot_q] ? ink : paper;
endmodule
