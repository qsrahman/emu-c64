# Converts the subset of as65 syntax used by 6502_decimal_test.a65 and
# 6502_interrupt_test.a65 into ca65 syntax. Use with `sed -E`.
s/\r$//

# Directives ca65 has no use for. Sections are chosen by the org mapping below.
/^[[:space:]]*noopt([[:space:]]*(;.*)?)?$/d
/^[[:space:]]*(data|bss|code)([[:space:]]*(;.*)?)?$/d
/^[[:space:]]*end[[:space:]]+[A-Za-z_]+[[:space:]]*(;.*)?$/d

# org -> linker segment
s/^[[:space:]]*org[[:space:]]+(zero_page|0)([[:space:]]*(;.*)?)?$/.segment "ZPDATA": zeropage/
s/^[[:space:]]*org[[:space:]]+data_segment([[:space:]]*(;.*)?)?$/.segment "DATA"/
s/^[[:space:]]*org[[:space:]]+(code_segment|\$200)([[:space:]]*(;.*)?)?$/.segment "CODE"/
s/^[[:space:]]*org[[:space:]]+\$fffa([[:space:]]*(;.*)?)?$/.segment "VECTORS"/

s/^([A-Za-z_][A-Za-z0-9_]*)[[:space:]]+equ[[:space:]]+/\1 = /

# Macros. as65 names the macro first and may use \1 without declaring it.
s/^([A-Za-z_][A-Za-z0-9_]*)[[:space:]]+macro[[:space:]]+([A-Za-z_][A-Za-z0-9_]*).*$/.macro \1 \2/
s/^([A-Za-z_][A-Za-z0-9_]*)[[:space:]]+macro([[:space:]]*(;.*)?)?$/.macro \1 p1/
/^\.macro I_set /,/endm/ s/\\1/ibit/g
s/\\1/p1/g
s/\\\?/_local/g
s/^[[:space:]]*endm([[:space:]]*(;.*)?)?$/.endmacro/

s/^([[:space:]]*)if([[:space:]])/\1.if\2/
s/^([[:space:]]*)else([[:space:]]*(;.*)?)?$/\1.else/
s/^([[:space:]]*)endif([[:space:]]*(;.*)?)?$/\1.endif/
s/!=/<>/g
s/^([A-Za-z_][A-Za-z0-9_]*)?([[:space:]]+)ds([[:space:]]+)/\1\2.res\3/
s/^([A-Za-z_][A-Za-z0-9_]*)?([[:space:]]+)db([[:space:]]+)/\1\2.byte\3/
s/^([A-Za-z_][A-Za-z0-9_]*)?([[:space:]]+)dw([[:space:]]+)/\1\2.word\3/
s/^([[:space:]]+)include([[:space:]]+)/\1.include\2/
