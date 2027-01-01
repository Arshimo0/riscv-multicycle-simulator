# Fibonacci(7) = 13, Store/Load to 0x0100, and M-Extension MUL (13 * 3 = 39)
    addi x1, x0, 0      # a = 0
    addi x2, x0, 1      # b = 1
    addi x3, x0, 7      # counter = 7
fib:
    add  x4, x1, x2     # next = a + b
    mv   x1, x2
    mv   x2, x4
    addi x3, x3, -1
    bne  x3, x0, fib
    sw   x1, 256(x0)    # M[0x0100] = 13
    lw   x5, 256(x0)    # x5 = 13
    addi x6, x0, 3
    mul  x7, x5, x6     # x7 = 39
    ebreak