# M-Extension arithmetic verification (MUL, MULH, DIV, REM)
    li   x1, 100000
    li   x2, 50000
    mul  x3, x1, x2     # low 32 bits of 5,000,000,000 = 0x2A05F200
    mulh x4, x1, x2     # high 32 bits = 1
    addi x5, x0, 47
    addi x6, x0, 5
    div  x7, x5, x6     # 9
    rem  x8, x5, x6     # 2
    ebreak