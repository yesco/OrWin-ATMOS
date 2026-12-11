.arch armv8-a
.text
.global _start

// --- Configuration ---
.equ N_TASKS,       3
.equ STACK_SIZE,    16384           // 16 KB per task
.equ SIGALRM,       14
.equ SA_RESTORER,   0x04000000
.equ SA_SIGINFO,    0x00000004
.equ SA_NODEFER,    0x40000000

// --- AArch64 Linux Syscall Numbers ---
.equ SYS_write,         64
.equ SYS_setitimer,     103
.equ SYS_rt_sigaction,  134
.equ SYS_rt_sigreturn,  139

// --- ucontext_t Offsets (relative to x2 = ucontext_t*) ---
// These offsets inside ucontext_t are fixed by the AArch64 Linux ABI:
.equ UC_REGS,       184             // ucontext.uc_mcontext.regs[0..30]
.equ UC_SP,         432             // ucontext.uc_mcontext.sp
.equ UC_PC,         440             // ucontext.uc_mcontext.pc
.equ UC_PSTATE,     448             // ucontext.uc_mcontext.pstate

_start:
    // 1. Install SIGALRM handler via rt_sigaction(14, &sigact, NULL, 8)
    mov     x0, #SIGALRM
    adr     x1, sigact
    mov     x2, #0
    mov     x3, #8
    mov     x8, #SYS_rt_sigaction
    svc     #0

    // 2. Start periodic timer via setitimer(ITIMER_REAL=0, &itimer_val, NULL)
    mov     x0, #0
    adr     x1, itimer_val
    mov     x2, #0
    mov     x8, #SYS_setitimer
    svc     #0

    // 3. Enter Task 0 directly on the initial stack
    mov     x0, #0
    b       task_entry

// --- Preemptive Context Switcher (Signal Handler) ---
// Kernel passes: x0 = signum, x1 = siginfo_t*, x2 = ucontext_t*, sp = rt_sigframe base
sig_handler:
    adr     x9, initialized
    ldr     w10, [x9]
    cbnz    w10, switch_task

    // --- One-Time Bootstrap on First Interrupt ---
    // Clone the kernel-generated rt_sigframe from Task 0 onto Tasks 1..N-1
    mov     w10, #1
    str     w10, [x9]               // initialized = 1

    mov     x11, sp                 // x11 = Task 0's rt_sigframe base
    sub     x12, x2, x11            // x12 = offset of ucontext_t from rt_sigframe base

    // Frame size = (saved_sp_in_ucontext - rt_sigframe_base), rounded up to 16 bytes
    ldr     x13, [x2, #UC_SP]       // x13 = Task 0's interrupted SP
    sub     x14, x13, x11           // x14 = exact byte size of kernel's rt_sigframe!

    mov     x15, #1                 // i = 1
    adr     x16, task_stacks
    adr     x17, task_sps
    adr     x18, task_entry

clone_loop:
    cmp     x15, #N_TASKS
    b.ge    switch_task

    // Compute top of stack for Task i: stack_top = task_stacks + (i + 1) * STACK_SIZE
    add     x0, x15, #1
    mov     x1, #STACK_SIZE
    mul     x0, x0, x1
    add     x3, x16, x0             // x3 = Task i's stack_top

    // Place Task i's rt_sigframe at (stack_top - frame_size)
    sub     x4, x3, x14             // x4 = Task i's rt_sigframe base
    and     x4, x4, #-16            // Ensure 16-byte alignment

    // Copy Task 0's live rt_sigframe (including valid fpsimd_context) to Task i
    mov     x5, x11                 // src = Task 0 frame
    mov     x6, x4                  // dst = Task i frame
    mov     x7, x14                 // count = frame_size
copy_frame:
    ldp     x0, x1, [x5], #16
    stp     x0, x1, [x6], #16
    subs    x7, x7, #16
    b.gt    copy_frame

    // Patch Task i's ucontext_t (located at x4 + x12)
    add     x5, x4, x12             // x5 = Task i's ucontext_t*
    str     x15, [x5, #UC_REGS]     // x0 = Task ID (i)
    str     x3,  [x5, #UC_SP]       // sp = Task i's stack_top
    str     x18, [x5, #UC_PC]       // pc = task_entry
    str     xzr, [x5, #UC_PSTATE]   // pstate = 0 (EL0t)

    // Record Task i's rt_sigframe SP in task_sps[i]
    str     x4, [x17, x15, lsl #3]

    add     x15, x15, #1
    b       clone_loop

switch_task:
    // Save current task's rt_sigframe SP into task_sps[current_task]
    adr     x9, current_task
    ldr     x10, [x9]
    adr     x11, task_sps
    mov     x12, sp
    str     x12, [x11, x10, lsl #3]

    // Advance current_task = (current_task + 1) % N_TASKS
    add     x10, x10, #1
    cmp     x10, #N_TASKS
    csel    x10, xzr, x10, eq
    str     x10, [x9]

    // Swap SP to next task's rt_sigframe and invoke rt_sigreturn!
    ldr     x12, [x11, x10, lsl #3]
    mov     sp, x12

sig_restorer:
    mov     x8, #SYS_rt_sigreturn
    svc     #0

// --- Worker Task Code ---
task_entry:
    add     w19, w0, #'0'
    sub     sp, sp, #16
    strb    w19, [sp]

work_loop:
    movz    x20, #0x0200, lsl #16
delay:
    subs    x20, x20, #1
    b.ne    delay

    mov     x0, #1
    mov     x1, sp
    mov     x2, #1
    mov     x8, #SYS_write
    svc     #0

    b       work_loop

// --- Read-Only Data ---
.section .rodata
.align 3
sigact:
    .quad   sig_handler
    .quad   SA_SIGINFO | SA_RESTORER | SA_NODEFER
    .quad   sig_restorer
    .quad   0

itimer_val:
    .quad   0, 50000
    .quad   0, 50000

// --- Writable BSS Data ---
.bss
.align 4
initialized:
    .word   0
.align 3
current_task:
    .quad   0
task_sps:
    .skip   N_TASKS * 8

.balign 16
task_stacks:
    .skip   N_TASKS * STACK_SIZE
