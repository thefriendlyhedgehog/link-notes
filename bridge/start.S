.hidden _DYNAMIC, __bss_start, __bss_end
.section .text.crt0, "ax"
.global _start
.hidden _start
_start:
    b       _start
    .word   _mod0 - _start
    .word   0
    .word   0

.balign 8
_mod0:
    .ascii  "MOD0"
    .word   _DYNAMIC - _mod0
    .word   __bss_start - _mod0
    .word   __bss_end - _mod0
    .word   0
    .word   0
    .word   _mod0_obj - _mod0

.section .text, "ax"
.global self_base
.hidden self_base
self_base:
    adr     x0, _start
    ret

.global hook_invoke_request_tramp
.hidden hook_invoke_request_tramp
hook_invoke_request_tramp:
    mov     x1, x19
    mov     x2, x29
    b       hook_invoke_request_c

.section .bss
.balign 8
_mod0_obj:
    .space  0x200
