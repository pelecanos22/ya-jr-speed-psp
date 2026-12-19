    .section .rodata
    .balign 16
    .global assets_cars
assets_cars:
    .incbin "assets_cars.bin"
    .global assets_cars_end
assets_cars_end:
    .balign 16
    .global font_s
font_s:
    .incbin "font_s.bin"
    .balign 16
    .global font_m
font_m:
    .incbin "font_m.bin"
    .balign 16
    .global font_l
font_l:
    .incbin "font_l.bin"
    .balign 16
