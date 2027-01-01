# Sum 4 words located at 0x0100 and store result (100) at 0x0110
    li   t0, 0x0100     # base pointer
    addi t1, zero, 4    # length = 4
    addi a0, zero, 0    # accumulator = 0
loop:
    lw   t2, 0(t0)
    add  a0, a0, t2
    addi t0, t0, 4
    addi t1, t1, -1
    bne  t1, zero, loop
    sw   a0, 0(t0)      # M[0x0110] = 100
    ebreak

.org 0x0100
    .word 10, 20, 30, 40