.text
.globl AnyDevKitElfExit
.type AnyDevKitElfExit,@function
AnyDevKitElfExit:
    mov $1, %eax
    syscall
    ud2
