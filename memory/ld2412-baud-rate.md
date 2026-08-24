---
name: ld2412-baud-rate
description: LD2412 radar default UART baud is 115200, not 256000 (that's LD2410's)
metadata:
  type: reference
---

The HLK-LD2412 mmWave radar used in this project has a default UART baud rate of **115200** (1 stop bit, no parity), confirmed by official protocol doc V1.05 and by empirical test (256000 produced garbage, 115200 produced clean frames `F4 F3 F2 F1 ... F8 F7 F6 F5`).

**Why it matters:** The commonly-cited 256000 is the default for the *LD2410 / LD2410C*, a different model. Using 256000 with the LD2412 yields garbled serial data and all-zero / frozen readings. Wasted significant debugging time on this.

**How to apply:** In any LD2412 sketch, `Serial2.begin(115200, SERIAL_8N1, RX, TX)`. Arduino library used: "LD2412" by Trent Tobias. Frame layout: header `F4 F3 F2 F1`, 21-byte frames, target state at buffer[8], static distance at buffer[12-13]. Wiring on ESP32-WROOM: radar TX→GPIO32, radar RX→GPIO33 (avoided 16/17 in case of PSRAM-equipped module).
