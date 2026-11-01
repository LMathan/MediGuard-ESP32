# MediGuard ESP32 Hardware Firmware

Production-grade embedded firmware for the **MediGuard Smart Clinical Medicine Storage & Monitoring System**, running on the **ESP32 DevKit 38-Pin USB-C** micro-controller.

It orchestrates real-time environmental monitoring across two separate clinical compartments:
1. **Normal Compartment** (15.0°C – 25.0°C): Room-temperature medications, tablets, dry suspensions.
2. **Cold Storage Compartment** (2.0°C – 8.0°C): Refrigerated biologics, insulins, vaccines, and eye drops.

---

## 1. Hardware Architecture & Electrical Pin Mapping

> [!CAUTION]
> **ELECTRICAL SAFETY & LOGIC LEVEL WARNINGS**:
> - ESP32 GPIOs operate strictly at **3.3V logic**. Never connect 5V or 12V signals directly to any GPIO pin.
> - **RC522 RFID Reader**: VCC MUST be connected to the **3.3V** rail (never 5V).
> - **LDR Sensors**: Connected to **ADC1** pins (GPIO 34 & 35). ADC1 is immune to Wi-Fi transmission interference (unlike ADC2 which is disabled during active Wi-Fi).
> - **Relay Module**: Must be optically isolated with a separate 5V/12V VCC supply and common GND. Relay activation is **DISABLED BY DEFAULT** in firmware for safety.

| Component | ESP32 GPIO | Pin Mode / Type | Electrical Characteristics & Notes |
| :--- | :--- | :--- | :--- |
| **Normal DHT22 Sensor** | `GPIO 4` | Digital Bidirectional | 3.3V VCC. 4.7kΩ–10kΩ pull-up to 3.3V. |
| **Cold DHT22 Sensor** | `GPIO 16` | Digital Bidirectional | 3.3V VCC. 4.7kΩ–10kΩ pull-up to 3.3V. |
| **Normal Door Switch** | `GPIO 32` | Digital Input (`INPUT_PULLUP`) | Magnetic Reed Switch. Switch to GND. LOW=Closed, HIGH=Open. |
| **Cold Door Switch** | `GPIO 33` | Digital Input (`INPUT_PULLUP`) | Magnetic Reed Switch. Switch to GND. LOW=Closed, HIGH=Open. |
| **OLED Display (SDA)** | `GPIO 21` | I²C Bus (Data) | SSD1306 0.96" 128x64 display. 3.3V VCC. |
| **OLED Display (SCL)** | `GPIO 22` | I²C Bus (Clock) | SSD1306 0.96" 128x64 display. 3.3V VCC. |
| **RC522 RFID (SCK)** | `GPIO 18` | SPI Bus (SCK) | VSPI Clock. 3.3V logic. |
| **RC522 RFID (MISO)** | `GPIO 19` | SPI Bus (MISO) | VSPI Master In Slave Out. |
| **RC522 RFID (MOSI)** | `GPIO 23` | SPI Bus (MOSI) | VSPI Master Out Slave In. |
| **RC522 RFID (SS/SDA)** | `GPIO 17` | Digital Output | Chip Select / NSS. 3.3V logic. |
| **RC522 RFID (RST)** | `GPIO 27` | Digital Output | Hardware Reset. 3.3V logic. |
| **Normal Compartment LDR** | `GPIO 34` | Analog Input (`ADC1_CH6`) | Voltage divider (LDR + 10kΩ to GND). Input only. |
| **Cold Compartment LDR** | `GPIO 35` | Analog Input (`ADC1_CH7`) | Voltage divider (LDR + 10kΩ to GND). Input only. |
| **Status LED: Normal (Green)** | `GPIO 2` | Digital Output | DevKit Onboard LED. Active-HIGH. Safe boot strapping pull-down to GND. |
| **Status LED: Alert (Red)** | `GPIO 14` | Digital Output | Active-HIGH. Series resistor 220Ω–330Ω to GND. |
| **Buzzer Signal** | `GPIO 25` | Digital Output | Transistor driver (NPN 2N2222) recommended. |
| **Relay CH1 / IN1 (Peltier Cooling)** | `GPIO 26` | Digital Output | **LOCKED OFF BY DEFAULT** (`ENABLE_PELTIER_OUTPUT=false`). Controls 12V Peltier cooling system. |
| **Relay CH2 / IN2 (Normal Fan)** | `GPIO 13` | Digital Output | **LOCKED OFF BY DEFAULT** (`ENABLE_FAN_OUTPUT=false`). Controls NCB C8025M12S 12V fan. |

---

## 2. Firmware Architecture & Module Structure

The firmware employs a non-blocking, timer-driven architecture where no sensor, display, or network operation blocks the cooperative loop:

```
include/
  config.h             # Network credentials, pin assignments, safety thresholds, and flags
  types.h              # Common structs (SystemTelemetry, CompartmentReading) and enums
  sensors_manager.h    # Sampling routines for DHT22s, debounced reed switches, and LDRs
  display_manager.h    # SSD1306 OLED layout, status header, metrics, and RFID scan modals
  rfid_manager.h       # MFRC522 SPI driver with 3-second debouncing and UID hex extraction
  actuators_manager.h  # Independent dual-channel relay drivers, buzzer chirps, heartbeat LED, and fail-safe watchdog
  network_manager.h    # Non-blocking Wi-Fi with backoff, NTP UTC clock, offline queue, and Supabase HTTPS POST
src/
  sensors_manager.cpp
  display_manager.cpp
  rfid_manager.cpp
  actuators_manager.cpp
  network_manager.cpp
  main.cpp             # Main scheduling loop and interactive Serial CLI
platformio.ini         # PlatformIO build configuration for esp32dev board
```

---

## 3. Telemetry Payload & Database Integration

Telemetry is transmitted via HTTPS POST to the Supabase Ingest Edge Function:
`https://bskjisnvumbsiwcahvyw.supabase.co/functions/v1/ingest-telemetry`

### Authenticated Request Headers:
```http
Content-Type: application/json
x-device-key: <YOUR_GENERATED_DEVICE_KEY>
```

### JSON Payload Schema (Matching `public.sensor_readings`):
```json
{
  "data_source": "hardware",
  "normal_temperature_c": 21.4,
  "normal_humidity_pct": 49.2,
  "cold_temperature_c": 4.6,
  "cold_humidity_pct": 53.8,
  "normal_door_open": false,
  "cold_door_open": false,
  "normal_light_detected": false,
  "cold_light_detected": false,
  "cooling_active": false,
  "normal_fan_active": false,
  "sensor_health": "healthy",
  "recorded_at": "2026-10-29T12:00:00Z"
}
```

> [!NOTE]
> `cooling_active` and `normal_fan_active` accurately reflect the firmware's **actual commanded hardware output states**. While safety switches are locked to `false`, both report `false` over telemetry to match physical reality, while local serial diagnostics display both the algorithmic thermal demand and hardware lock states.

---

## 4. Dual-Channel Relay Control, Wiring & Electrical Safety

The system controls a 12V 2-channel relay module equipped with Songle SRD-12VDC-SL-C electromechanical relays powered by a 12V 10A SMPS.

### 4.1 Electrical Safety & Optocoupler Isolation (CRITICAL)

> [!CAUTION]
> **REMOVE THE `VCC - JD-VCC` JUMPER BEFORE APPLYING POWER!**
> Most 12V relay modules arrive with a yellow/black shunt jumper connecting `VCC` to `JD-VCC`. If 12V is supplied with this jumper in place, **12V will backfeed through the optocoupler into ESP32 GPIO 26 and GPIO 13, instantly destroying the ESP32 microcontroller!**

#### Correct Control Header Wiring:
```
           ESP32 DevKit 38-Pin                     12V 2-Channel Relay Board
       ┌─────────────────────────┐               ┌─────────────────────────┐
       │                     3V3 │──────────────▶│ VCC (Opto Logic Supply) │
       │                 GPIO 26 │──────────────▶│ IN1 (CH1 Peltier Trigger)
       │                 GPIO 13 │──────────────▶│ IN2 (CH2 Fan Trigger)   │
       │                         │               │                         │
       │                         │      [!]      │ JD-VCC (REMOVE JUMPER)  │
       │                         │               └────┬────────────────────┘
       └─────────────────────────┘                    │
                                                      │
           12V 10A SMPS                               │
       ┌─────────────────────────┐                    │
       │                    +12V │────────────────────┘ (Powers 12V Relay Coils)
       │                     GND │────────────────────▶ Relay Board GND
       └─────────────────────────┘
```

1. **Jumper Configuration**: Pull the `VCC-JD-VCC` jumper off the 3-pin header.
2. **Relay Board VCC**: Connect strictly to **ESP32 3.3V (`3V3`)**. This powers the optocoupler infrared emitting diodes at safe 3.3V logic levels.
3. **Relay Board IN1**: Connect to **ESP32 GPIO 26** (Channel 1: Peltier Cooling).
4. **Relay Board IN2**: Connect to **ESP32 GPIO 13** (Channel 2: Normal Compartment Fan).
5. **Relay Board JD-VCC**: Connect to **12V 10A SMPS (+12V rail)**.
6. **Relay Board GND**: Connect to **12V 10A SMPS (GND / - rail)**.

---

### 4.2 Load-Side Terminal Wiring & Over-Current Protection

Each relay channel features three screw terminals:
- `COM`: Common terminal
- `NO`: Normally Open contact (disconnected when relay is OFF, closes when relay is energized)
- `NC`: Normally Closed contact (unconnected / unused in this system)

```
                       12V 10A SMPS (+12V)
                                │
          ┌─────────────────────┴─────────────────────┐
          │                                           │
     [ 6A Fuse ]                                 [ 1A Fuse ]
          │                                           │
   Relay 1 COM1 (GPIO 26)                      Relay 2 COM2 (GPIO 13)
   Relay 1 NO1                                 Relay 2 NO2
          │                                           │
          ├─────────────────┐                         ├─────────────────┐
          │ (+)             │ (+)                     │ (+)             │ (Cathode - Band)
    Peltier Element    Heatsink Fan              NCB C8025M12S     1N4007 Diode
       (TEC1-12706)         │                      12V Fan              │ (Anode)
          │ (-)             │ (-)                     │ (-)             │
          └────────┬────────┘                         └────────┬────────┘
                   │                                           │
                   └─────────────────────┬─────────────────────┘
                                         │
                               12V 10A SMPS (GND / -)
```

#### Channel 1 Load Assignment (Peltier Cooling System):
- **Terminal**: `COM1` $\rightarrow$ Connect to +12V SMPS via a **6A in-line fuse**.
- **Terminal**: `NO1` $\rightarrow$ Connect to Peltier positive (Red wire) and hot-side heatsink 12V fan (+).
- **Return**: Peltier negative (Black wire) and heatsink fan (-) $\rightarrow$ 12V SMPS GND.

#### Channel 2 Load Assignment (Normal Compartment Fan):
- **Fan Spec**: NCB C8025M12S (12V DC, 0.22A brushless DC fan).
- **Terminal**: `COM2` $\rightarrow$ Connect to +12V SMPS via a **0.5A–1A fast-blow in-line fuse**.
- **Terminal**: `NO2` $\rightarrow$ Connect to Fan positive (Red wire).
- **Return**: Fan negative (Black wire) $\rightarrow$ 12V SMPS GND.
- **Snubber**: Solder a 1N4007 or 1N5819 flyback diode in reverse parallel across the fan wires (Cathode/band to Red +, Anode to Black -) to suppress inductive turn-off spikes.

---

### 4.3 Active-High / Active-Low Polarity Configuration

Relay modules with PC817 optocouplers use **Active-LOW** logic:
- Setting GPIO `LOW` (0V) sinks current through the optocoupler LED $\rightarrow$ Relay clicks **ON**.
- Setting GPIO `HIGH` (3.3V) cuts current through the optocoupler LED $\rightarrow$ Relay turns **OFF**.

This is fully configurable in `include/config.h`:
```cpp
#define RELAY_IS_ACTIVE_LOW true  // Set false if using an active-high NPN-driven module
```

The firmware guarantees:
- Both relay GPIOs initialize to `RELAY_INACTIVE_LEVEL` immediately during boot before pin mode activation to prevent boot contact clicks.

---

### 4.4 Hardware Safety Switches in `include/config.h`

All relay outputs are disabled by default until electrical isolation and module wiring are confirmed:

```cpp
#define ENABLE_RELAY_OUTPUT     false  // Master relay safety lock (must be true for any coil to energize)
#define ENABLE_PELTIER_OUTPUT   false  // Channel 1 Peltier safety lock (keep false until cooling assembly is verified)
#define ENABLE_FAN_OUTPUT       false  // Channel 2 Fan safety lock (keep false until electrical compatibility verified)
```

#### Autonomous Control Thresholds & Anti-Short-Cycle Timers:
- **Cold Cooling (Channel 1)**: Turns ON when $T_{cold} > 6.5^\circ\text{C}$; turns OFF when $T_{cold} < 3.5^\circ\text{C}$. Minimum cycle timer: **60 seconds**.
- **Normal Fan (Channel 2)**: Turns ON when $T_{normal} > 24.0^\circ\text{C}$; turns OFF when $T_{normal} < 22.5^\circ\text{C}$. Minimum cycle timer: **15 seconds**.
- **Failsafe Sensor Watchdog**: If the cold or normal DHT22 sensor disconnects, reads `NAN`, or flags `SENSOR_FAULT`, its respective relay is **immediately forced OFF**.

---

### 4.5 Testing & Validation Procedure

Follow this verification checklist before operating under load:

1. **Static Cold Check (Power Off)**:
   - Use a digital multimeter in continuity mode to confirm that the `JD-VCC` shunt jumper is physically removed.
   - Verify that relay board `VCC` is connected to ESP32 `3V3` (NOT 5V, NOT 12V).
   - Verify that SMPS +12V is connected ONLY to `JD-VCC` and relay `COM` terminals through fuses.
2. **Bench Logic Test (Relay Output Disabled)**:
   - Flash the firmware with default flags (`ENABLE_RELAY_OUTPUT false`).
   - Open Serial Monitor (`115200 baud`) and send `status`.
   - Verify that both relays report `Lock: SAFETY LOCKED OFF`.
   - Verify that neither relay coil clicks during boot.
3. **Channel 2 Fan Test (Live Coil Verification)**:
   - Once wiring is confirmed, set `#define ENABLE_RELAY_OUTPUT true` and `#define ENABLE_FAN_OUTPUT true` (keep `#define ENABLE_PELTIER_OUTPUT false`).
   - Recompile and upload.
   - Warm the normal DHT22 sensor with your breath above $24.0^\circ\text{C}$.
   - Channel 2 relay LED should light up, the relay will click, and the fan will run.
   - Disconnect the normal DHT22 data wire: verify that the fan relay immediately cuts OFF.
4. **Channel 1 Peltier Verification**:
   - Only enable `#define ENABLE_PELTIER_OUTPUT true` once the Peltier element is clamped tightly between cold-side and hot-side heatsinks with thermal paste, and the hot-side exhaust fan is spinning. Running a Peltier without a heatsink will destroy it within 10 seconds.
3. **Network Resiliency & Offline Queue**:
   - If Wi-Fi is lost, local sensor monitoring, display, buzzer, and RFID operations continue without interruption.
   - Up to 10 historical readings are stored in a RAM FIFO queue and flushed with original timestamps once connectivity restores.
   - Reconnection uses exponential backoff (5s up to 60s max).

---

## 5. Compiling and Flashing

### Using PlatformIO CLI
From this directory (`MediGuard-ESP32`):

```bash
# 1. Compile the firmware
/Users/aitech/.platformio/penv/bin/pio run

# 2. Upload to connected ESP32
/Users/aitech/.platformio/penv/bin/pio run --target upload

# 3. Open Serial Monitor (115200 baud)
/Users/aitech/.platformio/penv/bin/pio device monitor -b 115200
```

---

## 6. Interactive Serial Monitor Commands

Open the Serial Monitor at **115200 baud** to access the live diagnostics console:

| Command | Action |
| :--- | :--- |
| `status` or `s` | Prints complete real-time diagnostics: Wi-Fi RSSI, IP, temperatures, door states, LDR ADC, relay status, packet counters. |
| `send` or `tx` | Forces an immediate telemetry transmission to Supabase. |
| `beep` | Tests the buzzer with a 100ms audible chirp. |
| `scan_wifi` | Scans and lists all visible 2.4GHz Wi-Fi access points and signal levels. |
| `interval <S>` | Updates telemetry reporting interval dynamically (e.g. `interval 30`). |
| `help` or `?` | Displays available interactive commands. |

---

## 7. Supabase Device Registration (Security Notice)

> [!IMPORTANT]
> Do NOT use the example/test key `mg_dev_sec_c3_test_987654321` in production. It is a publicly exposed credential in git history.
> Generate a fresh, cryptographically random key:
> ```bash
> openssl rand -hex 16
> # Example output: 3b9e4a81f20d6c55981240a17eb9102c
> ```

1. Set your newly generated key in `include/config.h`:
   ```cpp
   #define DEVICE_API_KEY "YOUR_GENERATED_KEY_HERE"
   ```

2. Register the device key in the Supabase SQL Editor:
   ```sql
   INSERT INTO public.devices (
       id,
       user_id,
       device_name,
       model_version,
       serial_number,
       is_online,
       data_source
   ) VALUES (
       gen_random_uuid(),
       '<YOUR_SUPABASE_AUTH_USER_UUID>', -- Find in Supabase Auth > Users
       'MediGuard ESP32 Hardware Box #01',
       'ESP32-MediGuard-v1',
       'YOUR_GENERATED_KEY_HERE',        -- Matches DEVICE_API_KEY exactly
       true,
       'hardware'
   );
   ```
