module gates_demo(
    input a, input b, input c,
    output y_and, output y_nand, output y_or, output y_nor,
    output y_xor, output y_xnor, output y_buf, output y_not,
    output y_and3
);
    and  g_and (y_and, a, b);
    nand g_nand(y_nand, a, b);
    or   g_or  (y_or, a, b);
    nor  g_nor (y_nor, a, b);
    xor  g_xor (y_xor, a, b);
    xnor g_xnor(y_xnor, a, b);
    buf  g_buf (y_buf, a);
    not  g_not (y_not, a);
    and  g_and3(y_and3, a, b, c);
endmodule
