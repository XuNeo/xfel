# t113_ddr_payload 调研笔记

## 现象

执行 `xfel ddr t113-s3` 后，`0x020000c0` (PE_CFG0) 由 `0xffffffff` 变为 `0xffff66ff`，即 PE2/PE3 被重映射为 UART0 TX/RX (func=6)。

## payload 内部结构

载入地址 `0x00028000`，总 24064 字节，eGON.BT0 SPL 格式：

```
+0x00  ARM B 指令      → 跳到 0x283c8 (代码入口)
+0x04  "eGON.BT0" magic
+0x0c  checksum        (mksunxi 校验和)
+0x10  length          (0x4bc0 = 19392, 8KB 对齐前)
+0x38  ddr3_param_t    (xfel 调用约定: chip_ddr 写入 ddr3 参数)
+0xbc  pin mux table   (port,pin,func,...)
+0x3c8 ARM32 启动代码  (push lr → bl bss_clear → enable I-cache → blx 0x2d0c0 → return)
+0x...  Thumb-2 主体   (sys-uart, sys-clock, sys-dram)
```

pin table 关键条目：

```
0xbc  05 02 06 01 ff ff 00 00   PE2 func=6 (UART0 TX)
0xc4  05 03 06 01 ff ff 00 00   PE3 func=6 (UART0 RX)
```

## GPIO 写入指令链

调用链 `0x2d0c0 (DDR main) → bl 0x2a154 (UART pin init wrapper) → bl 0x2a2f4 (gpio_config_pins helper)`。helper 中：

| 偏移 | 指令 | 作用 |
|---|---|---|
| `0x2a346` | `add.w r3, r3, #0x2000000` | r3 = port*0x30 + 0x2000000 = 0x20000F0 |
| `0x2a34e` | `sub.w r1, r3, #0x30` | r1 = 0x020000C0 (PE_CFG0) |
| `0x2a362` | `ldr r4, [r5, #0]` | 读 PE_CFG0 |
| `0x2a37c` | `bic.w r4, r4, r2` | 清 PE2/PE3 nibble |
| `0x2a38e` | `orrs r4, r2` | 设入 func=6 |
| **`0x2a43a`** | **`str r4, [r5, #0]`** | **写 0xffff66ff 到 0x020000C0** |

## 第一步：NOP 补丁（已 commit `c6ac8c7`）

最干净的修复点是 `0x2d0ce` 处 `bl 0x2a154`（调用 UART pin init），4 字节 Thumb-2 编码 `fd f7 41 f8`。替换为两条 Thumb NOP `00 bf 00 bf`，整个 GPIO 配置流程跳过，DDR 控制器和 PHY 训练正常进行。

C 数组偏移 `0x50ce`（`chips/r528_t113.c` 第 3906–3907 行）。

## 第二步：源码溯源

### xboot 是 payload 的二级使用者

xfel 仓库的 `t113_ddr_payload[]` 与 xboot 仓库 `src/arch/arm32/mach-t113s3/sys-dram.c` 中的 `ddr_bin[]` (commit `f10c219`, 2022-02-16) **逐字节相同**，差异仅为我们打的 4 字节 NOP。两者来自同一上游（推测为全志 sun20iw1 BSP 的 boot0/sboot DRAM 驱动）。

### xboot 已源码化，xfel 未跟上

xboot 在 commit **`4ba2a8e`** (2023-05-30) `[t113]remove prebuild binary initdram, using source code` 把 prebuilt blob 替换为开源 C 源码：

- `mach-t113s3/sys-dram.c` 1326 行真代码
- `mach-t113s3/sys-uart.c:36-37` 即写 `0x020000c0` 配置 PE2/PE3 的源码
  ```c
  /* Config GPIOE2 and GPIOE3 to txd0 and rxd0 */
  addr = 0x020000c0 + 0x0;
  ```
- `mach-t113s3/include/t113/reg-dram.h` 寄存器定义

xfel 仓库的 `chips/r528_t113.c` 仍嵌入 2022-02 时期的 prebuilt blob，未跟随 xboot 这次源码化。

### mksunxi checksum 算法

源码：`xboot/developments/sunxi/mksunxi/mksunxi.c`

```
length = ALIGN(header.length, 8192);
header.length   = length;
header.checksum = 0x5F0A6C39;
sum = sum of all u32 words from offset 0 to length;
header.checksum = sum;
```

**注意**：xfel 通过 `fel_write + fel_exec` 直接执行 payload，BROM 在 FEL 模式下**不**校验该 checksum，所以手动改字节无需重算。

## 直接用 xboot 源码编译替换的可行性

工具链：`gcc-arm-linux-gnueabihf` (apt 包)，xboot MCFLAGS 要求 `armv7-a + ARM mode + hard-float`，标准 `arm-none-eabi-gcc` 缺该 multilib，必须用 hf 工具链。

编译 `make PLATFORM=arm32-t113s3` 成功，但产物与 xfel 期望不兼容：

| | xboot SPL | xfel `t113_ddr_payload` |
|---|---|---|
| 大小 | 49152 B (8KB 对齐后) | 24064 B (length 19392) |
| 入口偏移 | 0x40 | 0x3c8 |
| `.ddr.param` 位置 | linker section | 硬编码 offset 0x38 |
| 完成行为 | 加载主 xboot（**不返回**） | `mov pc, lr` **返回** BROM |
| 包含模块 | start + uart + clock + dram + jtag + mmu + decompress + hash + verify + spinor + spinand + copyself | 仅 start + uart + clock + dram |

**核心矛盾**：xfel 期望 payload 是 mini-SPL（DDR init 完成后 return），xboot 的 SPL 是完整 bootloader 第一阶段（DDR init 后跳主 xboot）。

要"不修改源码、直接编译替换"做不到，需至少改 xboot 的 `start.S` 让 DDR init 完成后 `bx lr` 返回。

## 当前状态

- ✅ 第一步 NOP 补丁已 commit、已 user 测试通过
- ✅ 真源码定位：xboot `mach-t113s3` (4ba2a8e 之后)
- ✅ checksum 算法清楚
- ⏸ 第二步"重编译替换"止于调研——存在源码可用，但 xfel 期望的 mini-SPL 形态需要在 xboot 之外做包装，不属于零修改场景

## 后续如需推进

可选路径（未执行）：

1. **写独立 mini-SPL 项目** —— 在 `payloads/r528_t113/ddr/` 下新建源码，复用 xboot 的 `sys-dram.c/sys-uart.c/sys-clock.c`（不修改），自写 `start.S + link.ld + Makefile`，DDR init 后 `bx lr`。参考 `payloads/d1_f133/d1-ddr/`（RISC-V 已有同模式实现）。
2. **patch xboot start.S** —— 用 xboot mach-t113s3 完整编译，单点修改 `start.S` 让 DDR init 后返回 BROM，提取 SPL 替换 xfel payload。

## 参考

- xfel commit `c5c2cd0` (2022-02-16) — 当前 payload 引入
- xfel commit `c6ac8c7` (本次) — NOP 补丁
- xboot commit `f10c219` (2022-02-16) — 同期 xboot prebuilt blob 更新
- xboot commit `4ba2a8e` (2023-05-30) — xboot prebuilt → 源码化
- 全志论坛 [bbs.aw-ol.com/topic/4102](https://bbs.aw-ol.com/topic/4102/) — 上游确认 DRAM init 代码不开源、需直接联系 IP 提供方
