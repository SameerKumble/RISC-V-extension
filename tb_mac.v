`timescale 1ns/1ps
module tb_mac;
    reg clk = 0, resetn = 0;
    reg pcpi_valid = 0;
    reg [31:0] pcpi_insn = 0, pcpi_rs1 = 0, pcpi_rs2 = 0;
    wire pcpi_wr, pcpi_wait, pcpi_ready;
    wire [31:0] pcpi_rd;

    picorv32_pcpi_mac dut (
        .clk(clk), .resetn(resetn),
        .pcpi_valid(pcpi_valid), .pcpi_insn(pcpi_insn),
        .pcpi_rs1(pcpi_rs1), .pcpi_rs2(pcpi_rs2),
        .pcpi_wr(pcpi_wr), .pcpi_rd(pcpi_rd),
        .pcpi_wait(pcpi_wait), .pcpi_ready(pcpi_ready)
    );

    always #5 clk = ~clk;

    reg signed [63:0] ref_acc;
    reg signed [63:0] sa, sb;
    integer errors = 0, i, r;
    reg [31:0] a, b, got, exp;
    reg gotwr, expwr;

    // Act like the core: hold valid until ready, then drop it.
    task do_op(input [2:0] f3, input [31:0] ta, input [31:0] tb,
               output [31:0] rd_out, output wr_out);
        integer t;
        begin
            @(negedge clk);
            pcpi_insn  = {7'b0000000, 5'd0, 5'd0, f3, 5'd10, 7'b0101011};
            pcpi_rs1   = ta;
            pcpi_rs2   = tb;
            pcpi_valid = 1;
            t = 0;
            @(negedge clk);
            while (!pcpi_ready && t < 16) begin
                @(negedge clk);
                t = t + 1;
            end
            if (!pcpi_ready) begin
                $display("ERROR: no ready within 16 cycles (f3=%b)", f3);
                errors = errors + 1;
            end
            rd_out = pcpi_rd;
            wr_out = pcpi_wr;
            @(negedge clk);        // core has seen ready and dropped valid
            pcpi_valid = 0;
        end
    endtask

    // Unit must stay silent for instructions that are not its own.
    task check_silent(input [31:0] insn);
        integer t;
        begin
            @(negedge clk);
            pcpi_insn = insn; pcpi_rs1 = $urandom; pcpi_rs2 = $urandom;
            pcpi_valid = 1;
            for (t = 0; t < 20; t = t + 1) begin
                @(negedge clk);
                if (pcpi_ready || pcpi_wr) begin
                    $display("ERROR: unit answered foreign insn %h", insn);
                    errors = errors + 1;
                end
            end
            pcpi_valid = 0;
        end
    endtask

    initial begin
        repeat (3) @(negedge clk);
        resetn = 1;
        ref_acc = 0;

        do_op(3'b000, 0, 0, got, gotwr);       // mac.clr
        if (gotwr) begin $display("ERROR: mac.clr wrote rd"); errors = errors + 1; end

        // directed: 0x80000000 * 0x80000000 = 2^62
        do_op(3'b001, 32'h80000000, 32'h80000000, got, gotwr);
        sa = $signed(32'h80000000); ref_acc = ref_acc + sa * sa;
        if (got !== ref_acc[31:0]) begin $display("ERROR directed mac lo"); errors = errors + 1; end
        do_op(3'b100, 0, 0, got, gotwr);
        if (got !== ref_acc[63:32]) begin $display("ERROR directed rdhi: %h", got); errors = errors + 1; end

        // random mix, with edge values and 0..3 idle cycles between ops
        for (i = 0; i < 5000; i = i + 1) begin
            r = $urandom % 12;
            case ($urandom % 6)
                0: a = 32'h80000000;
                1: a = 32'h7fffffff;
                2: a = 32'hffffffff;
                3: a = 0;
                default: a = $urandom;
            endcase
            case ($urandom % 6)
                0: b = 32'h80000000;
                1: b = 32'h7fffffff;
                2: b = 32'hffffffff;
                3: b = 1;
                default: b = $urandom;
            endcase

            if (r == 0) begin
                do_op(3'b000, a, b, got, gotwr);
                ref_acc = 0;
                expwr = 0; exp = got;               // rd value not checked
            end else if (r == 1) begin
                do_op(3'b011, a, b, got, gotwr);
                exp = ref_acc[31:0]; expwr = 1;
            end else if (r == 2) begin
                do_op(3'b100, a, b, got, gotwr);
                exp = ref_acc[63:32]; expwr = 1;
            end else begin
                do_op(3'b001, a, b, got, gotwr);
                sa = $signed(a); sb = $signed(b);
                ref_acc = ref_acc + sa * sb;
                exp = ref_acc[31:0]; expwr = 1;
            end

            if (got !== exp || gotwr !== expwr) begin
                errors = errors + 1;
                $display("ERROR i=%0d r=%0d a=%h b=%h got=%h/%b exp=%h/%b",
                         i, r, a, b, got, gotwr, exp, expwr);
            end

            repeat ($urandom % 4) @(negedge clk);

            if (i % 100 == 0) begin
                check_silent({7'b0000001, 5'd0, 5'd0, 3'b000, 5'd10, 7'b0110011}); // MUL
                check_silent({7'b0000001, 5'd0, 5'd0, 3'b100, 5'd10, 7'b0110011}); // DIV
                check_silent({7'b0000000, 5'd0, 5'd0, 3'b010, 5'd10, 7'b0101011}); // custom-1, unused funct3
                check_silent({7'b0000001, 5'd0, 5'd0, 3'b001, 5'd10, 7'b0101011}); // custom-1, funct7 != 0
            end
        end

        if (errors == 0) $display("MAC UNIT: ALL TESTS PASSED");
        else             $display("MAC UNIT: %0d ERRORS", errors);
        $finish;
    end
endmodule
