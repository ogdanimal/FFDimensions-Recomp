/* "ref" build (docs/REFERENCE.md): glue between the original arm64 libjniproxy.so, running natively, and the host
 * shims. Only assembled when FFD_REF is on (CMakeLists.txt). x18 and tpidr_el0 are never touched: the native code
 * reads the real bionic TLS. Frame layout = ref_frame_t in runtime.c:
 *   0 x0-x7, 64 x8, 72 caller sp, 80 caller lr, 96 q0-q7 (224 bytes). */
    .text
    .balign 16

/* Native code called an import stub (thunk region): x16 = thunk index, x30 = native return address. */
    .globl ffd_ref_entry
    .type ffd_ref_entry, %function
ffd_ref_entry:
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    sub sp, sp, #224
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    str x8, [sp, #64]
    add x9, x29, #16
    str x9, [sp, #72]
    ldr x9, [x29, #8]
    str x9, [sp, #80]
    stp q0, q1, [sp, #96]
    stp q2, q3, [sp, #128]
    stp q4, q5, [sp, #160]
    stp q6, q7, [sp, #192]
    mov x0, sp
    mov x1, x16
    bl ffd_ref_dispatch
    ldp x0, x1, [sp, #0]
    ldp q0, q1, [sp, #96]
    ldp q2, q3, [sp, #128]
    mov sp, x29
    ldp x29, x30, [sp], #16
    ret
    .size ffd_ref_entry, . - ffd_ref_entry

/* void ffd_ref_call(void *frame, uint64_t fn): call fn natively with x0-x7, x8, q0-q7 from the frame; store
 * x0, x1, q0-q3 back. */
    .globl ffd_ref_call
    .type ffd_ref_call, %function
ffd_ref_call:
    stp x29, x30, [sp, #-32]!
    mov x29, sp
    str x0, [sp, #16]
    mov x9, x0
    mov x10, x1
    ldp q0, q1, [x9, #96]
    ldp q2, q3, [x9, #128]
    ldp q4, q5, [x9, #160]
    ldp q6, q7, [x9, #192]
    ldr x8, [x9, #64]
    ldp x0, x1, [x9, #0]
    ldp x2, x3, [x9, #16]
    ldp x4, x5, [x9, #32]
    ldp x6, x7, [x9, #48]
    blr x10
    ldr x9, [x29, #16]
    stp x0, x1, [x9, #0]
    stp q0, q1, [x9, #96]
    stp q2, q3, [x9, #128]
    ldp x29, x30, [sp], #32
    ret
    .size ffd_ref_call, . - ffd_ref_call
