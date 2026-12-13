.text
.balign 4
.global mod_entry
mod_entry:
    mov a12,a3
    mov a4,a2
    mov a2,a3
    mov a3,a4
    call0 q9_main
    call0 q9_exit
1:  j 1b
