# Arithmetic/Logical shifts, signed comparison (SLT), and JAL/JALR subroutine call
    addi a0, zero, -16
    addi a1, zero, 2
    sra  t0, a0, a1     # -16 >> 2 = -4 (0xFFFFFFFC)
    srl  t1, a0, a1     # 0xFFFFFFF0 >>> 2 = 0x3FFFFFFC
    slt  t2, a0, a1     # -16 < 2 -> 1
    jal  ra, double_val
    ebreak
double_val:
    sll  a2, a1, a1     # 2 << 2 = 8
    jalr zero, ra, 0