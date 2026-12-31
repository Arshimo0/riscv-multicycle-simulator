# RISC-V Multi-Cycle Datapath & RTL Specification

![Common-Bus Datapath](./datapath.jpg)

## 1. Fetch & Decode (`T0` – `T5`)

| Cycle | Condition | Micro-Operations (RTL) |
| :--- | :--- | :--- |
| **T0** | Always | `MAR <- PC` |
| **T1** | Always | `IR <- M[MAR]`, `PC <- PC + 4` |
| **T2** | Always | `OPCODE <- IR[6:0]`, `FUNCT3 <- IR[14:12]`, `FUNCT7 <- IR[31:25]` |
| **T3** | `U` | `IMM[31:12] <- IR[31:12]`, `GAR <- IR[11:7]` |
| **T3** | `J` | `GAR <- IR[11:7]`, `IMM[20\|10:1\|11\|19:12] <- IR[31:12]` |
| **T3** | `R \| I \| S \| B` | `GAR <- IR[19:15]` |
| **T4** | `R \| S \| B` | `RS1 <- G[GAR]`, `GAR <- IR[24:20]` |
| **T4** | `I` | `RS1 <- G[GAR]`, `IMM <- IR[31:20]`, `GAR <- IR[11:7]` |
| **T5** | `R` | `RS2 <- G[GAR]`, `GAR <- IR[11:7]` |
| **T5** | `S` | `RS2 <- G[GAR]`, `IMM[11:5] <- IR[31:25]`, `IMM[4:0] <- IR[11:7]` |
| **T5** | `B` | `RS2 <- G[GAR]`, `IMM[12\|10:5] <- IR[31:25]`, `IMM[4:1\|11] <- IR[11:7]` |

## 2. Execution Micro-Operations (`T4` – `T7`)

### R-Type (`OPCODE = 0110011`)
| Cycle | `FUNCT3` | `FUNCT7` | Instruction | RTL |
| :--- | :---: | :---: | :--- | :--- |
| **T6** | `0x0` | `0x00` | `ADD` | `G[GAR] <- RS1 + RS2`, `SC <- 0` |
| **T6** | `0x0` | `0x20` | `SUB` | `G[GAR] <- RS1 - RS2`, `SC <- 0` |
| **T6** | `0x4` | `0x00` | `XOR` | `G[GAR] <- RS1 ^ RS2`, `SC <- 0` |
| **T6** | `0x6` | `0x00` | `OR` | `G[GAR] <- RS1 \| RS2`, `SC <- 0` |
| **T6** | `0x7` | `0x00` | `AND` | `G[GAR] <- RS1 & RS2`, `SC <- 0` |
| **T6** | `0x1` | `0x00` | `SLL` | `G[GAR] <- RS1 << RS2`, `SC <- 0` |
| **T6** | `0x5` | `0x00` | `SRL` | `G[GAR] <- RS1 >> RS2 (logical)`, `SC <- 0` |
| **T6** | `0x5` | `0x20` | `SRA` | `G[GAR] <- RS1 >> RS2 (arithmetic)`, `SC <- 0` |
| **T6 / T7** | `0x2` | `0x00` | `SLT` | `T6: RS1 - RS2 (signed)` → `T7: G[GAR] <- N, SC <- 0` |
| **T6 / T7** | `0x3` | `0x00` | `SLTU` | `T6: RS1 - RS2 (unsigned)` → `T7: G[GAR] <- N, SC <- 0` |
| **T6** | `0x0` | `0x01` | `MUL` | `G[GAR] <- (RS1 * RS2)[31:0]`, `SC <- 0` |
| **T6** | `0x1` | `0x01` | `MULH` | `G[GAR] <- (RS1 * RS2)[63:32]`, `SC <- 0` |
| **T6** | `0x4` | `0x01` | `DIV` | `G[GAR] <- RS1 / RS2`, `SC <- 0` |
| **T6** | `0x6` | `0x01` | `REM` | `G[GAR] <- RS1 % RS2`, `SC <- 0` |

### I-Type (`0010011`, `0000011`, `1100111`)
| Cycle | Opcode / `FUNCT3` | Instruction | RTL |
| :--- | :--- | :--- | :--- |
| **T5** | `0010011` / `0x0` | `ADDI` | `G[GAR] <- RS1 + IMM`, `SC <- 0` |
| **T5 / T6** | `1100111` / `0x0` | `JALR` | `T5: G[GAR] <- PC + 4` → `T6: PC <- RS1 + IMM, SC <- 0` |
| **T5 / T6** | `0000011` / `0x1` | `LH` | `T5: MAR <- RS1 + IMM` → `T6: G[GAR] <- M[MAR][15:0], SC <- 0` |
| **T5 / T6** | `0000011` / `0x2` | `LW` | `T5: MAR <- RS1 + IMM` → `T6: G[GAR] <- M[MAR][31:0], SC <- 0` |

### S-Type (`0100011`)
| Cycle | `FUNCT3` | Instruction | RTL |
| :--- | :---: | :--- | :--- |
| **T6** | `0x1 \| 0x2` | `SH / SW` | `MAR <- RS1 + IMM` |
| **T7** | `0x1` | `SH` | `M[MAR][15:0] <- RS2[15:0]`, `SC <- 0` |
| **T7** | `0x2` | `SW` | `M[MAR][31:0] <- RS2[31:0]`, `SC <- 0` |

### B-Type (`1100011`)
| Cycle | `FUNCT3` | Flag Condition | Instruction | RTL |
| :--- | :---: | :---: | :--- | :--- |
| **T6** | `0x0, 0x1, 0x4, 0x5` | — | Signed Compare | `RS1 - RS2 (signed)` → update `P, N, Z` |
| **T6** | `0x6, 0x7` | — | Unsigned Compare | `RS1 - RS2 (unsigned)` → update `P, N, Z` |
| **T7** | `0x0` | `Z` | `BEQ` | `PC <- PC + IMM`, `SC <- 0` |
| **T7** | `0x1` | `!Z` | `BNE` | `PC <- PC + IMM`, `SC <- 0` |
| **T7** | `0x4` | `N` | `BLT` | `PC <- PC + IMM`, `SC <- 0` |
| **T7** | `0x5` | `Z \| P` | `BGE` | `PC <- PC + IMM`, `SC <- 0` |
| **T7** | `0x6` | `N` | `BLTU` | `PC <- PC + IMM`, `SC <- 0` |
| **T7** | `0x7` | `P \| Z` | `BGEU` | `PC <- PC + IMM`, `SC <- 0` |

### U-Type & J-Type
| Cycle | Opcode | Instruction | RTL |
| :--- | :---: | :--- | :--- |
| **T4** | `0110111` | `LUI` | `G[GAR] <- IMM << 12`, `SC <- 0` |
| **T4 / T5** | `0010111` | `AUIPC` | `T4: RS2 <- IMM << 12` → `T5: G[GAR] <- PC + RS2, SC <- 0` |
| **T4 / T5** | `1101111` | `JAL` | `T4: G[GAR] <- PC + 4` → `T5: PC <- PC + IMM, SC <- 0` |