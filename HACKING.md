# Hacking on MeteoriC-65

What to do when you change the compiler, the grammar, the JIT or the lib:
how to test it, and how the results get checked in.

The rules for the code itself (comments, file layout, cc65 limits) are in
[PARSE.INSTRUCTIONS](PARSE.INSTRUCTIONS).

<!-- toc -->

- [Once per clone](#once-per-clone)
- [The loop](#the-loop)
- [Before pushing](#before-pushing)
- [After a pull](#after-a-pull)
- [The backends](#the-backends)
- [The files](#the-files)
- [Comparing runs](#comparing-runs)
- [The hooks](#the-hooks)
- [Writing a test](#writing-a-test)

<!-- /toc -->

## Once per clone

```
./githooks-install
```

- the hooks in `githooks/` (git clone doesn't copy hooks)
- the merge driver of the `.result` files (a pull never conflicts on them)

The first `./ptest` asks where `TMP/` goes (a symlink to the system's tmp).

## The loop

1. Edit.
2. `./ptest-host`: the sanity check: pc-O0, ivm, zsim, arm-Or (one
   run's us: +-200% allowed), Csyntax (clang -fsyntax-only).
3. `./ptest-analyze ptest-host.out`: what got worse (and better) than
   `ptest-host.result`.
4. Worse? Fix it, or say why it is OK.
5. OK: `cp ptest-host.out ptest-host.result`
6. `git commit -a`: code and `ptest-host.result` together.

The commit checks it again (see [The hooks](#the-hooks)): with the code
changed and no fresh `ptest-host.result`, it runs `./ptest-host` itself
and refuses a regression.

## Before pushing

1. `./ptest`: every backend, cc65 and oscar64 too, about 9 minutes.
2. `./ptest-analyze`: `ptest.out` against `ptest.result`.
3. OK: `cp ptest.out ptest.result`, commit it.
4. `git push`

The push refuses a `.result` that is not from the code pushed with it.

## After a pull

`git pull --rebase` (or a merge) never conflicts on `ptest.result` /
`ptest-host.result`: `githooks/ptest-merge` keeps yours, stamped
`merged`. Those are old numbers for new code, so the push wants a new run:

```
./ptest && ./ptest-analyze && cp ptest.out ptest.result
git commit -m "ptest.result: after the pull" ptest.result
```

## The backends

| name  | what                                              | ptest     | ptest-host | unit                    |
| ----- | ------------------------------------------------- | --------- | ---------- | ----------------------- |
| ivm   | the C VM: cc65-built in sim65 (ptest), host build | yes       | yes        | cycles; ptest-host: ops |
| asm   | the asm VM, in sim65                              | yes       | -          | cycles                  |
| fix   | the asm VM, mem[] at a fixed place, in sim65      | yes       | -          | cycles                  |
| zsim  | the JIT's sim65 image, mem[] in zero page         | yes       | yes        | cycles                  |
| ztap  | the JIT's Atmos .tap                              | size only | -          | -                       |
| jit   | the same JIT on the host's 6502 sim (cpu6502.c)   | yes       | -          | cycles                  |
| zit   | the same, mem[] in zero page (-z)                 | yes       | -          | cycles                  |
| cc65  | cc65's own build of the test (cl65 -Os)           | yes       | -          | cycles                  |
| oscar | oscar64's build (-Os)                             | yes       | -          | cycles                  |
| lib   | a test-NAME-asm.asm: ivm-lib's routines alone     | yes       | -          | cycles                  |

- norun: built, not run: only its size counts.
- ops: VM ops run (parse.x -DIVM_OPS), not 6502 cycles.
- B/BC: the backend's bytes per .ivm byte.
- BC: the bytecode's length (ptest-host's ivm line).

A result line, the same in both (ptest-analyze reads them):

```
= 257,604 cycles (  343 bytes) - ivm   - test-addr                ptest
=   162 ops (  343 B, 267 BC) - ivm   - test-addr                 ptest-host
= norun ( 1003 B) - zsim  - test-addr  2.92 B/BC                  ptest-host
=   1,746 cycles (  995 B) - jit   - test-addr  2.90 B/BC
=       - FAILED            - asm   - test-addr
= 267,694 cycles (  343 bytes) - asm   - test-addr  DIFFERS 6/6
```

DIFFERS k/n: k of n output lines differ from test-NAME.out.

## The files

| file              | what                              | in git |
| ----------------- | --------------------------------- | ------ |
| ptest.out         | the last `./ptest` run            | no     |
| ptest.result      | `./ptest`'s accepted results      | yes    |
| ptest-host.out    | the last `./ptest-host` run       | no     |
| ptest-host.result | `./ptest-host`'s accepted results | yes    |
| ptest-SPEC.out    | a part: `./ptest 'loop-*'`        | no     |
| TMP/              | every test's files and logs       | no     |
| test-NAME.c       | a test                            | yes    |
| test-NAME.out     | its expected output (gcc's)       | yes    |

A run never changes a `.result`: you copy it over when it is OK.

A full run's first line is `= src HASH`: `./ptest-stamp`, one hash of the
code it ran (the compiler, c.bnf, the lib, the tests and the scripts, not
the docs).

## Comparing runs

```
./ptest-analyze                      ptest.out vs ptest.result
./ptest-analyze ptest-host.out       vs ptest-host.result
./ptest-analyze ptest-loop-ALL.out   a part vs ptest.result
./ptest-analyze -30                  ptest.out vs ptest.result 30 commits back
./ptest-analyze NEW.out OLD.out      any two
./ptest | ./ptest-analyze -          live, as each test finishes
```

- reports: new breaks, new diffs, bigger, slower (more than 1 %)
- and what got better (`-q`: only the regressions)
- exit 1 on a regression: each one needs an OK (in the commit message)

## The hooks

| hook                 | when                  | checks                                     |
| -------------------- | --------------------- | ------------------------------------------ |
| githooks/pre-commit  | git commit            | a staged .result is from the staged code   |
|                      |                       | code changed: ./ptest-host, no regression  |
| githooks/pre-push    | git push              | the newest pushed .result is from its code |
| githooks/ptest-merge | a pull, merge, rebase | keeps ours, stamped "merged": no conflict  |

- Docs only (*.md, TODO.md, notes): nothing runs.
- Skip a check: `git commit --no-verify`, `git push --no-verify`.

## Writing a test

`test-NAME.c`: plain C that gcc compiles too. gcc is the reference.

```c
printf("name:\texpected\n\t\t");      // the case, and what C gives
...the values...
printf("\n");
```

Its expected output: `gcc test-NAME.c putn.c && ./a.out > test-NAME.out`
(see test-compare-signed.c's header for the flags). Then
`./ptest-host NAME`, `./ptest NAME`.
