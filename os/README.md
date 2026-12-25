# MAYN Operating Systems (`os/`)

- **`os/forth/`** — **MAYN-OS** (Forth-2012 OS: `maynos.fth`, `gui_demo.fth`, `test_os.fth`). Run with `make test-os`, `make test-gui`, or `make run-gui`.
- **`os/c/`** — **MAYN-C-OS** (C OS + on-chip self-hosting native C JIT: `mayncos.c`, `os_cc.h`). Run with `make test-cos` or `make run-cos`.
- **`os/worker.masm`** — Shared multi-core worker kernel run on Cores `1..N-1` for SMP job dispatch (used by both OSes).
- **`os/boot_sd.masm`** — Shared Stage-1 standalone cold-boot ROM (`make boot-hex`).
