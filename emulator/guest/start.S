    .section .text.start
    .globl _start
    .type _start, @function
_start:
    la sp, __stack_top
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    la t0, __bss_start
    la t1, __bss_end
1:
    bgeu t0, t1, 2f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 1b
2:
    la s0, __init_array_start
    la s1, __init_array_end
3:
    bgeu s0, s1, 4f
    lw t0, 0(s0)
    addi s0, s0, 4
    jalr ra, 0(t0)
    j 3b
4:
    call main
    ebreak
5:
    j 5b
