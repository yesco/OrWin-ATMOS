# Makefile - MeteoriC-65's tools, built when a source changed
#
#   make            the default: mc
#   make mc         all of MeteoriC's tools (ptest runs it first)
#   make ivm.sim    just one (each run script: one line, see deps' mk)
#   make -B ivm.sim rebuild anyway (FORCE=1 ./ivm foo: the same)
#
# The targets are the files built, not the scripts' names: ./pc ./ivm
# are files too, make would take them as built already.
#
# One recipe a tool: before, each script had its own copy, and they
# drifted (ivm-jit.x -g or -O2 -g, jit-arm.x with CSV_READ or not).
#
# CSV_READ: the host's builds have it by default (ivm.c); the cc65
# ones only with -DCSV_READ (the VMs here: the sql tests)
#
# Later: orwin (the OS) gets its own target next to mc.

.DEFAULT_GOAL := mc

# a failed build: no half-written target left to run
.DELETE_ON_ERROR:

# one at a time: the cc65 builds all compile ivm.c in here (ivm.s,
# ivm.o), side by side they'd write over each other's
.NOTPARALLEL:

# ivm.c and what it #includes; sim6502.cfg: the cc65 builds' memory map
IVM_SRC = ivm.c ivm-gc.c timing.c ivm-blob.c ivm-lisp-safe.c ivm-jit.c \
  ivm-walk.c cpu6502.c disasm.c ivm-print.c ivm-jtable.c ivm-btable.c \
  ivm-image.c ivm-print.h sim6502.cfg

# parse.c and what it #includes (ivm.c too)
PARSE_SRC = parse.c bnf2bin.c ivm-gen.c parse-syms.c $(IVM_SRC)

# ivm-lib.asm and what it .includes
LIB_SRC = ivm-lib.asm ivm-lisp.asm

# a recipe changed: its target again (all of them: it's one file)
MK = Makefile

# make print-PARSE_SRC: a list's value (ptest-stamp: the files ptest
# depends on)
print-%:
	@echo $($*)


# ---- mc: MeteoriC's tools ----

# arm: only on an aarch64 host (its JIT's images run here)
ifeq ($(shell uname -m),aarch64)
  ARM_TOOLS = jit-arm.x ivm-lib-arm.bin ivm-lib-arm-z.bin
endif

mc: host sim libs

# the host's: compilers, the JIT, the counting / tracing VMs
host: parse.x parse-sql.x mclisp.x mclisp-v.x ivm-jit.x ivm-jit-t.x ivm-count.x \
  ivm-trace.x bnf2bin.x c.bnf.bin $(ARM_TOOLS)

# cc65's, run on sim65: the VMs, the 6502 JIT, the compiler
# (not parse-run.sim: too big for 64K today, ./parse still tries it)
sim: ivm.sim ivm-noivm.sim ivm-asm.sim ivm-fixed.sim ivm-jit.sim \
  parse.sim

# ivm-lib as binaries, for the host compiler (ivm-jit.x -o)
libs: ivm-lib-sim6502.bin ivm-lib-atmos.bin

# the compiled programs' images, all rebuilt by the scripts: parse.x's
# .ivm .sym (both names: foo.c.ivm, the old foo.ivm), the 6502 JIT's
# .ivm.sim, their .ivm.log. Only what git ignores (none is in git);
# the tools (*.x *.sim) stay: make clean is safe at any time
clean:
	git ls-files -z --others --ignored --exclude-standard -- \
	  '*.ivm' '*.sym' '*.ivm.sim' '*.ivm.log' | xargs -0 rm -f --

.PHONY: mc host sim libs clean


# ---- the host's ----

# the compiler: ./pc ./lc ./tc ./bcpl ./mc
parse.x: $(PARSE_SRC) $(MK)
	clang -DSYMS -DRUN -DVERBOSE -DIVM_OPS -O3 parse.c -o $@

# ./sql's (./mc on a .sql): the same as parse.x now (the host has
# CSV_READ by default, ivm.c). TODO: ./sql on parse.x, this one gone
parse-sql.x: $(PARSE_SRC) sql.bnf $(MK)
	clang -DSYMS -DRUN -DVERBOSE -DIVM_OPS -O3 parse.c -o $@

# ./mclisp's VM; -v: counting ops (25% slower)
mclisp.x: $(PARSE_SRC) $(MK)
	clang -DRUN -O3 parse.c -o $@

mclisp-v.x: $(PARSE_SRC) $(MK)
	clang -DRUN -DIVM_OPS -O3 parse.c -o $@

# the JIT on the host's 6502 simulator, its -o images: ./jit, ptest's
# jit zit zsim ztap, ./oric, ./mclisp
ivm-jit.x: $(IVM_SRC) $(MK)
	clang -DMEMMAP -DVERBOSE -DJIT -O2 -g ivm.c -o $@

# ptest's timed one (jit zit zsim ztap): no VERBOSE, its listing is
# printed inside the codegen and would be counted
ivm-jit-t.x: $(IVM_SRC) $(MK)
	clang -DMEMMAP -DJIT -O2 ivm.c -o $@

# the arm JIT: ptest's arm rows, ./sql -arm, ./mclisp -arm
jit-arm.x: $(IVM_SRC) $(MK)
	clang -DJIT -DHOSTSIM -O2 ivm.c -o $@

# ./ivm-count ./ivm-trace
ivm-count.x: $(IVM_SRC) $(MK)
	clang -DCOUNTOPS -g ivm.c -o $@

ivm-trace.x: $(IVM_SRC) $(MK)
	clang -DTRACE -g ivm.c -o $@

# ./mcprof.x PROG: a pc sampling profiler (ptrace; no simpleperf)
mcprof.x: mcprof.c
	clang -O2 mcprof.c -o $@

# the grammar as a binary, for the 6502 parse.sim (and oscar's)
bnf2bin.x: bnf2bin.c $(MK)
	clang -O2 bnf2bin.c -o $@

c.bnf.bin: c.bnf bnf2bin.x
	./bnf2bin.x c.bnf


# ---- cc65's (sim65) ----

# the C VM: ./ivm. ivm-lib.asm: intern prin1 readline clock (IVM_VM:
# in a VM, cc65's zero page)
ivm.sim: $(IVM_SRC) $(LIB_SRC) $(MK)
	cl65 -DCSV_READ -Oirs -T -l ivm.lst -vm -C sim6502.cfg -t sim6502 -m ivm.map -o $@ ivm.c --asm-define IVM_VM ivm-lib.asm

# no VM: its size difference (./ivm lists both)
ivm-noivm.sim: $(IVM_SRC) $(MK)
	cl65 -DNOIVM -vm -C sim6502.cfg -Oirs -t sim6502 -m ivm-noivm.map -o $@ ivm.c

# the asm VMs: ./ivm-asm ./ivm-fix. IVM_LIBGC (./ivm-asm): ivm-lib.asm's
# cons and GC
ivm-asm.sim: $(IVM_SRC) $(LIB_SRC) ivm-vm.asm $(MK)
	cl65 -DIVMASM -DIVM_LIBGC -DCSV_READ -Oirs -C sim6502.cfg -t sim6502 -vm -m ivm-asm.map -o $@ --asm-define CSV_READ ivm-vm.asm ivm.c --asm-define IVM_VM --asm-define IVM_ASM --asm-define IVM_LIBGC ivm-lib.asm

ivm-fixed.sim: $(IVM_SRC) $(LIB_SRC) ivm-fixed.asm $(MK)
	cl65 -DFIXED -DCSV_READ -Oirs -C sim6502.cfg -t sim6502 -vm -m ivm-fixed.map -o $@ --asm-define CSV_READ ivm-fixed.asm ivm.c --asm-define IVM_VM --asm-define IVM_ASM ivm-lib.asm

# the 6502 JIT, built by cafix (its listings merged): ./ivm-jit
ivm-jit.sim: $(IVM_SRC) $(LIB_SRC) cafix cafix.py $(MK)
	./cafix

# the compiler on the 6502: ./parse
parse.sim: $(PARSE_SRC) $(MK)
	cl65 -T -l parse.lst -t sim6502 -Oirs -o $@ parse.c -vm -m parse.map

parse-run.sim: $(PARSE_SRC) $(MK)
	cl65 -DRUN -t sim6502 -Oirs -o $@ parse.c


# ---- ivm-lib binaries (mklib) ----

# one target each: a one-target rebuild can't leave the other stale
ivm-lib-sim6502.bin: $(LIB_SRC) mklib
	./mklib sim6502

ivm-lib-atmos.bin: $(LIB_SRC) mklib
	./mklib atmos

ivm-lib-arm.bin: ivm-lib-arm.asm mklib
	./mklib arm

ivm-lib-arm-z.bin: ivm-lib-arm.asm mklib
	./mklib arm-z
