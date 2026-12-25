# MAYN Programmable Network & NoC Architecture

## 1. Overview

Because MAYN is a pure memory-to-memory move architecture (`SRC -> DST`), all system scaling—additional RAM, I/O, dedicated ALUs/compute units, eFPGA regions, and multi-core communication—is expressed as **memory-mapped reads and writes** over a programmable interconnect.

For small systems (2–16 cores), the interconnect can be a **programmable crossbar**. For large SoCs (100+ cores + eFPGA), it scales to a **2D Mesh Network-on-Chip (NoC)** where every tile has a lightweight XY router and a local programmable address mapper.

```mermaid
flowchart LR
    subgraph Tile["MAYN Tile (x, y)"]
        Core["MAYN Core<br/>(32b or 64b)"]
        Mapper["Programmable<br/>Muxer / Mapper"]
        Router["2D Mesh<br/>XY Router"]
        Core <-->|"addr, wdata, rdata, we, ready"| Mapper
        Mapper <-->|"NoC Packets"| Router
    end

    Router <-->|"N"| N["Tile (x, y-1)"]
    Router <-->|"S"| S["Tile (x, y+1)"]
    Router <-->|"W"| W["Tile (x-1, y)"]
    Router <-->|"E"| E["Tile (x+1, y)"]
```

---

## 2. Core-to-Network Interface (`ready` / `stall`)

Each core connects to its local **Programmable Muxer** via a synchronous word-addressed bus with backpressure:
- `mem_addr` (32b or 64b): Word address
- `mem_wdata` / `mem_rdata`: Word data
- `mem_we`: Write enable (`0` = read, `1` = write)
- `mem_valid`: Core has an active request
- `mem_ready`: Network/device accepts or completes the request (`0` = core stalls)

### Async / Decoupled Execution
- **Non-blocking writes**: Writes to compute modules, mailboxes, or I/O can assert `mem_ready = 1` as soon as the packet is accepted into the router buffer, allowing the core to continue executing immediately.
- **Blocking-on-read**: Reading a result address from a busy module holds `mem_ready = 0` until the response packet returns, giving automatic synchronization without extra instructions.

---

## 3. Per-Core Programmable Muxer (Segment Mapper)

Rather than a full page table, each core has a small **8- or 16-entry Segment Table** (e.g., indexed by the top 3–4 bits of `mem_addr`):

| Address Range | Target |
| :--- | :--- |
| `0x0000 .. 0x0007` | Core registers (`IP..SW`) |
| `0x0008 .. 0x000F` | **Muxer Control Registers** (always local, unmapped) |
| Window `0 .. N-1` | Programmable `(tile_x, tile_y, remote_base, valid)` |

### Muxer Control Registers (`0x0008 .. 0x000F`)
- `0x0008` (`MAP_IDX`): Select segment window `0 .. N-1`
- `0x0009` (`MAP_TILE`): Target `(tile_x, tile_y)`
- `0x000A` (`MAP_BASE`): Remote base word-offset added to the window offset
- `0x000B` (`MAP_CTRL`): Enable / read-only / lock bits

---

## 4. 2D Mesh NoC & Routing

- **Topology**: 2D Mesh with **XY dimension-ordered routing** (deadlock-free, minimal router logic).
- **Packet Types**:
  - `READ_REQ`: `(src_tile, dst_tile, remote_addr)`
  - `READ_RESP`: `(src_tile, dst_tile, rdata)`
  - `WRITE_REQ`: `(src_tile, dst_tile, remote_addr, wdata)`
- **Clock Domains (Optional CDC)**: Each tile can run on its own clock if a 4-phase `req`/`ack` or small async FIFO is placed at the router-to-device boundary.

---

## 5. Device Discovery & Allocation

A **System Directory / Arbiter** lives at a well-known coordinate (e.g., `(0, 0)`):
1. A core maps `(0, 0)` into one of its windows and writes a device-type request (e.g., `REQ_ALU`, `REQ_EFPGA_REGION`, `REQ_SRAM`).
2. The Directory returns a granted `(tile_x, tile_y, base_addr)` lease (or `0` if busy).
3. The core programs one of its muxer windows with that `(tile_x, tile_y, base_addr)` and immediately accesses the device via normal `->` / `<-` instructions.
