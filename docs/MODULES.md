# MAYN Standard Memory-Mapped Modules

All modules connect to the NoC/muxer via the standard word-addressed `valid`/`ready`/`we` interface (`docs/NETWORK.md`). Modules use **non-blocking writes** (returning `ready = 1` immediately) and **blocking-on-read** for results when computation is in flight.

---

## 1. ALU Module

Because MAYN has no arithmetic opcodes, computation is offloaded to memory-mapped ALU modules. Each operation has its own read address—reading that address returns the operation's result directly without needing a separate `CMD` write. Writing to either `OP_A` or `OP_B` speculatively starts multi-cycle operations (such as `MUL`), while combinational operations (`ADD`, `SUB`, logic, shifts, comparisons) are ready immediately.

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | `OP_A` | R/W | First operand |
| `0x01` | `OP_B` | R/W | Second operand |
| `0x02` | `STATUS` | R | Bit 0: `busy`, Bit 1: `zero`, Bit 2: `carry/overflow` |
| `0x04` | `ADD` | R | `OP_A + OP_B` (stalls `ready = 0` until complete) |
| `0x05` | `SUB` | R | `OP_A - OP_B` |
| `0x06` | `MUL` | R | `OP_A * OP_B` |
| `0x07` | `AND` | R | `OP_A & OP_B` |
| `0x08` | `OR` | R | `OP_A \| OP_B` |
| `0x09` | `XOR` | R | `OP_A ^ OP_B` |
| `0x0A` | `SHL` | R | `OP_A << OP_B` |
| `0x0B` | `SHR` | R | `OP_A >> OP_B` (logical) |
| `0x0C` | `ASR` | R | `OP_A >>> OP_B` (arithmetic) |
| `0x0D` | `EQ` | R | `OP_A == OP_B ? 1 : 0` |
| `0x0E` | `LT` | R | `OP_A < OP_B ? 1 : 0` (signed) |
| `0x0F` | `LTU` | R | `OP_A < OP_B ? 1 : 0` (unsigned) |

---

## 2. Shared SRAM / Memory Tile

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x0000 .. N-1` | `MEM` | R/W | Word-addressed SRAM array |
| `N` | `LOCK` | R/W | Test-and-set mutex: reading returns `0` and atomically sets to `1`; writing `0` releases |

---

## 3. Mailbox / Inter-Core FIFO

Provides low-overhead message passing between cores without polling shared RAM.

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | `TX` | W | Push word into FIFO (stalls if full) |
| `0x01` | `RX` | R | Pop word from FIFO (stalls if empty) |
| `0x02` | `STATUS` | R | `[15:0]` = current fill count, Bit 16: `empty`, Bit 17: `full` |

---

## 4. Timer / Sleep Module

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | `CYCLES` | R | Free-running cycle counter |
| `0x01` | `WAKE_AT` | W | Set target cycle count |
| `0x02` | `WAIT` | R | Stalls `ready = 0` until `CYCLES >= WAKE_AT` (zero-power/zero-busy-wait sleep) |

---

## 5. UART / Console I/O

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | `TX_DATA` | W | Write byte/word to transmit (stalls if TX FIFO full) |
| `0x01` | `RX_DATA` | R | Read received byte/word (stalls if RX FIFO empty) |
| `0x02` | `STATUS` | R | Bit 0: `rx_ready`, Bit 1: `tx_full` |

---

## 6. eFPGA Region Wrapper

Allows chip users to load custom hardware accelerators into an embedded FPGA fabric tile.

| Offset | Name | Access | Description |
| :--- | :--- | :--- | :--- |
| `0x00` | `CTRL` | R/W | Bit 0: `reset_fabric`, Bit 1: `enable`, Bit 2: `reconfig_start` |
| `0x01` | `BITSTREAM` | W | Stream bitstream words into eFPGA configuration port |
| `0x02` | `STATUS` | R | Bit 0: `configured`, Bit 1: `user_busy` |
| `0x10 ..` | `USER_MMIO` | R/W | Passed directly to user logic inside the eFPGA (`valid`/`ready`/`we`) |
