`timescale 1ns/1ps
// Crossings between the 50 MHz CPU clock (clk) and the 25 MHz peripheral clock (pclk).
// Writes carry a toggle handshake: the CPU holds the payload and flips a flag, and the
// slower side captures the payload when the flag edge arrives. That requires writes to be
// further apart than the handshake latency, which holds for characters and scroll events.
// Reads are synchronized into the CPU domain. The keyboard keeps its data stable while
// ready is high, so both signals pass through the same two-stage synchronizer.
module lab12_cdc(
    input wire clk,
    input wire reset,
    input wire first_write,
    input wire cursor_write,
    input wire key_pop,
    input wire [31:0] write_data,
    output wire key_ready_cpu,
    output wire [7:0] key_data_cpu,
    output reg [31:0] seconds_cpu,
    input wire pclk,
    input wire periph_reset,
    input wire key_ready,
    input wire [7:0] key_data,
    input wire [31:0] seconds,
    output reg [6:0] first_row,
    output reg [15:0] cursor,
    output reg pop
);
    // CPU side payloads, held until the peripheral side has captured them.
    reg [6:0] first_hold = 7'd0;
    reg [15:0] cursor_hold = 16'd0;
    reg first_toggle = 1'b0;
    reg cursor_toggle = 1'b0;
    reg pop_toggle = 1'b0;
    // The tick holds its value for a second, so capturing it on the flag edge is safe.
    reg [31:0] seconds_hold = 32'd0;
    reg seconds_toggle = 1'b0;

    always @(posedge clk) begin
        if (reset) begin
            first_toggle <= 1'b0;
            cursor_toggle <= 1'b0;
            pop_toggle <= 1'b0;
        end else begin
            if (first_write) begin
                first_hold <= write_data[6:0];
                first_toggle <= ~first_toggle;
            end
            if (cursor_write) begin
                cursor_hold <= write_data[15:0];
                cursor_toggle <= ~cursor_toggle;
            end
            if (key_pop) pop_toggle <= ~pop_toggle;
        end
    end

    // Peripheral side: three stages so the edge detector never sees a metastable stage.
    (* ASYNC_REG = "TRUE" *) reg [2:0] first_sync = 3'b0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] cursor_sync = 3'b0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] pop_sync = 3'b0;
    always @(posedge pclk) begin
        if (periph_reset) begin
            first_row <= 7'd0;
            cursor <= 16'd0;
            pop <= 1'b0;
            first_sync <= 3'b0;
            cursor_sync <= 3'b0;
            pop_sync <= 3'b0;
        end else begin
            first_sync <= {first_sync[1:0], first_toggle};
            if (first_sync[2] ^ first_sync[1]) first_row <= first_hold;
            cursor_sync <= {cursor_sync[1:0], cursor_toggle};
            if (cursor_sync[2] ^ cursor_sync[1]) cursor <= cursor_hold;
            pop_sync <= {pop_sync[1:0], pop_toggle};
            pop <= pop_sync[2] ^ pop_sync[1];
        end
    end

    // CPU side: keyboard read signals, matched stages so ready and data stay aligned.
    (* ASYNC_REG = "TRUE" *) reg [1:0] ready_sync = 2'b0;
    (* ASYNC_REG = "TRUE" *) reg [7:0] data_meta = 8'd0;
    (* ASYNC_REG = "TRUE" *) reg [7:0] data_sync = 8'd0;
    (* ASYNC_REG = "TRUE" *) reg [2:0] seconds_sync = 3'b0;
    always @(posedge clk) begin
        if (reset) begin
            ready_sync <= 2'b0;
            data_meta <= 8'd0;
            data_sync <= 8'd0;
            seconds_sync <= 3'b0;
            seconds_cpu <= 32'd0;
        end else begin
            ready_sync <= {ready_sync[0], key_ready};
            data_meta <= key_data;
            data_sync <= data_meta;
            seconds_sync <= {seconds_sync[1:0], seconds_toggle};
            if (seconds_sync[2] ^ seconds_sync[1]) seconds_cpu <= seconds_hold;
        end
    end
    assign key_ready_cpu = ready_sync[1];
    assign key_data_cpu = data_sync;

    always @(posedge pclk) begin
        if (periph_reset) begin
            seconds_hold <= 32'd0;
            seconds_toggle <= 1'b0;
        end else if (seconds_hold != seconds) begin
            seconds_hold <= seconds;
            seconds_toggle <= ~seconds_toggle;
        end
    end
endmodule
