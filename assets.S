    .section .rodata
    .balign 16
    .global assets_cars
assets_cars:
    .incbin "assets_cars.bin"
    .global assets_cars_end
assets_cars_end:
    .balign 16

    .section .rodata
    .balign 16
    .global font_atlas
font_atlas:
    .incbin "font_atlas.bin"
