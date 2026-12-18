module key_decode(
    input wire clk, reset, consume,
    input wire [7:0] scan,
    output reg [7:0] key
);
    reg released, extended_key, left_shift, right_shift, ctrl;
    wire shift = left_shift | right_shift;

    always @(posedge clk) begin
        if (reset) begin
            released <= 0;
            extended_key <= 0;
            left_shift <= 0;
            right_shift <= 0;
            ctrl <= 0;
        end else if (consume) begin
            if (!extended_key && scan == 8'h12) left_shift <= !released;
            if (!extended_key && scan == 8'h59) right_shift <= !released;
            /* Left Ctrl is 14; right Ctrl is E0 14. Break is F0 14 (after E0). */
            if (scan == 8'h14) ctrl <= !released;
            released <= scan == 8'hf0;
            if (scan != 8'hf0) extended_key <= scan == 8'he0;
        end
    end

    always @* begin
        key = 0;
        if (consume && !released && !extended_key) begin
            if (ctrl) begin
                if (scan == 8'h21) key = 8'h03; // Ctrl+C: ETX, never plain 'c'
            end else begin
            case (scan)
                8'h45: key = shift ? 8'h29 : 8'h30;
                8'h16: key = shift ? 8'h21 : 8'h31;
                8'h1e: key = shift ? 8'h40 : 8'h32;
                8'h26: key = shift ? 8'h23 : 8'h33;
                8'h25: key = shift ? 8'h24 : 8'h34;
                8'h2e: key = shift ? 8'h25 : 8'h35;
                8'h36: key = shift ? 8'h5e : 8'h36;
                8'h3d: key = shift ? 8'h26 : 8'h37;
                8'h3e: key = shift ? 8'h2a : 8'h38;
                8'h46: key = shift ? 8'h28 : 8'h39;
                8'h1c: key = shift ? 8'h41 : 8'h61;
                8'h32: key = shift ? 8'h42 : 8'h62;
                8'h21: key = shift ? 8'h43 : 8'h63;
                8'h23: key = shift ? 8'h44 : 8'h64;
                8'h24: key = shift ? 8'h45 : 8'h65;
                8'h2b: key = shift ? 8'h46 : 8'h66;
                8'h34: key = shift ? 8'h47 : 8'h67;
                8'h33: key = shift ? 8'h48 : 8'h68;
                8'h43: key = shift ? 8'h49 : 8'h69;
                8'h3b: key = shift ? 8'h4a : 8'h6a;
                8'h42: key = shift ? 8'h4b : 8'h6b;
                8'h4b: key = shift ? 8'h4c : 8'h6c;
                8'h3a: key = shift ? 8'h4d : 8'h6d;
                8'h31: key = shift ? 8'h4e : 8'h6e;
                8'h44: key = shift ? 8'h4f : 8'h6f;
                8'h4d: key = shift ? 8'h50 : 8'h70;
                8'h15: key = shift ? 8'h51 : 8'h71;
                8'h2d: key = shift ? 8'h52 : 8'h72;
                8'h1b: key = shift ? 8'h53 : 8'h73;
                8'h2c: key = shift ? 8'h54 : 8'h74;
                8'h3c: key = shift ? 8'h55 : 8'h75;
                8'h2a: key = shift ? 8'h56 : 8'h76;
                8'h1d: key = shift ? 8'h57 : 8'h77;
                8'h22: key = shift ? 8'h58 : 8'h78;
                8'h35: key = shift ? 8'h59 : 8'h79;
                8'h1a: key = shift ? 8'h5a : 8'h7a;
                8'h0e: key = shift ? 8'h7e : 8'h60;
                8'h4e: key = shift ? 8'h5f : 8'h2d;
                8'h55: key = shift ? 8'h2b : 8'h3d;
                8'h54: key = shift ? 8'h7b : 8'h5b;
                8'h5b: key = shift ? 8'h7d : 8'h5d;
                8'h5d: key = shift ? 8'h7c : 8'h5c;
                8'h4c: key = shift ? 8'h3a : 8'h3b;
                8'h52: key = shift ? 8'h22 : 8'h27;
                8'h41: key = shift ? 8'h3c : 8'h2c;
                8'h49: key = shift ? 8'h3e : 8'h2e;
                8'h4a: key = shift ? 8'h3f : 8'h2f;
                8'h29: key = 8'h20;
                8'h5a: key = 8'h0d;
                8'h66: key = 8'h08;
                8'h76: key = 8'h1b; // Esc: cancel the sound-bank list
                default: key = 0;
            endcase
            end
        end
    end
endmodule
