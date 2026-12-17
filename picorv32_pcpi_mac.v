module picorv32_pcpi_mac (
    input             clk, resetn,
    input             pcpi_valid,
    input      [31:0] pcpi_insn,
    input      [31:0] pcpi_rs1,
    input      [31:0] pcpi_rs2,
    output reg        pcpi_wr,
    output reg [31:0] pcpi_rd,
    output reg        pcpi_wait,
    output reg        pcpi_ready
);
    // custom-1 opcode, funct7 = 0
    wire mine = pcpi_valid && pcpi_insn[6:0] == 7'b0101011
                           && pcpi_insn[31:25] == 7'b0000000;
    wire [2:0] f3 = pcpi_insn[14:12];

    reg [63:0] acc;
    wire signed [63:0] prod = $signed(pcpi_rs1) * $signed(pcpi_rs2);
    wire        [63:0] acc_next = acc + prod;

    always @(posedge clk) begin
        pcpi_wr    <= 0;
        pcpi_ready <= 0;
        pcpi_wait  <= 0;
        if (!resetn) begin
            acc <= 0;
        end else if (mine && !pcpi_ready) begin
            case (f3)
                3'b000: begin  // mac.clr
                    acc <= 0;
                    pcpi_ready <= 1;
                end
                3'b001: begin  // mac
                    acc <= acc_next;
                    pcpi_rd <= acc_next[31:0];
                    pcpi_wr <= 1;
                    pcpi_ready <= 1;
                end
                3'b011: begin  // mac.rdlo
                    pcpi_rd <= acc[31:0];
                    pcpi_wr <= 1;
                    pcpi_ready <= 1;
                end
                3'b100: begin  // mac.rdhi
                    pcpi_rd <= acc[63:32];
                    pcpi_wr <= 1;
                    pcpi_ready <= 1;
                end
                default: ;     
            endcase
        end
    end
endmodule
