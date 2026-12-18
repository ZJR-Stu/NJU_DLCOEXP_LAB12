`timescale 1ns/1ps
module keyboard_mmio(
    input wire clk, reset, ps2_clk, ps2_data, pop,
    output wire ready,
    output wire [7:0] data
);
    reg [7:0] chars [0:31];
    reg [5:0] head, tail;
    wire [7:0] scan, key, ascii;
    reg after_e0;
    wire scan_ready;
    assign ready = head != tail;
    assign data = chars[head[4:0]];
    wire full = (head[4:0] == tail[4:0]) && (head[5] != tail[5]);
    wire consume = scan_ready && (!full || pop);

    ps2_keyboard receiver(.clk(clk), .clrn(!reset), .ps2_clk(ps2_clk), .ps2_data(ps2_data),
                          .data(scan), .ready(scan_ready), .nextdata_n(!consume), .overflow());
    key_decode decoder(.clk(clk), .reset(reset), .consume(consume), .scan(scan), .key(ascii));

    // A break sequence is E0 F0 code, so only a make code immediately follows E0.
    always @(posedge clk)
        if (reset) after_e0 <= 0;
        else if (consume) after_e0 <= scan == 8'he0;
    assign key = consume && after_e0 && scan == 8'h7d ? 8'h80 :
                 consume && after_e0 && scan == 8'h7a ? 8'h81 :
                 consume && after_e0 && scan == 8'h75 ? 8'h82 :
                 consume && after_e0 && scan == 8'h72 ? 8'h83 : ascii;

    always @(posedge clk) begin
        if (reset) begin
            head <= 0;
            tail <= 0;
        end else begin
            if (pop && ready) head <= head + 1'b1;
            if (key != 0) begin
                chars[tail[4:0]] <= key;
                tail <= tail + 1'b1;
            end
        end
    end
endmodule
