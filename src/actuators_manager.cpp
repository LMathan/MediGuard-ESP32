#include "actuators_manager.h"

ActuatorsManager::ActuatorsManager()
    : _coolingActive(false),
      _fanActive(false),
      _coolingDemanded(false),
      _fanDemanded(false),
      _beepEndTime(0),
      _beeping(false),
      _lastHeartbeatTime(0),
      _heartbeatState(false),
      _lastAlarmBeepTime(0),
      _alarmBeepState(false),
      _lastCoolingStateChange(0),
      _lastFanStateChange(0) {
}

void ActuatorsManager::begin() {
    Serial.println(F("[ACTUATORS] Initializing buzzer, status LEDs, and dual-channel relay outputs..."));

    // Configure Status LEDs
    pinMode(PIN_LED_NORMAL, OUTPUT);
    digitalWrite(PIN_LED_NORMAL, LOW);

    pinMode(PIN_LED_ALERT, OUTPUT);
    digitalWrite(PIN_LED_ALERT, LOW);

    // Configure Buzzer
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_BUZZER, LOW);

    // Configure Dual-Channel Relay Outputs (Songle SRD-12VDC-SL-C)
    // CRITICAL: Pre-charge output latch to INACTIVE before setting pin direction to avoid boot glitches
    digitalWrite(PIN_RELAY_COOLING, RELAY_INACTIVE_LEVEL);
    pinMode(PIN_RELAY_COOLING, OUTPUT);
    digitalWrite(PIN_RELAY_COOLING, RELAY_INACTIVE_LEVEL);

    digitalWrite(PIN_RELAY_FAN, RELAY_INACTIVE_LEVEL);
    pinMode(PIN_RELAY_FAN, OUTPUT);
    digitalWrite(PIN_RELAY_FAN, RELAY_INACTIVE_LEVEL);

    _coolingActive = false;
    _fanActive = false;
    _coolingDemanded = false;
    _fanDemanded = false;

    // Safety and electrical configuration diagnostics
    Serial.printf("[ACTUATORS:RELAY] Relay Logic: ACTIVE-%s (Active=%s, Inactive=%s)\n",
                  RELAY_IS_ACTIVE_LOW ? "LOW" : "HIGH",
                  RELAY_IS_ACTIVE_LOW ? "LOW" : "HIGH",
                  RELAY_IS_ACTIVE_LOW ? "HIGH" : "LOW");

    if (!ENABLE_RELAY_OUTPUT) {
        Serial.println(F("[ACTUATORS:SAFETY] MASTER RELAY LOCK: DISABLED (ENABLE_RELAY_OUTPUT=false)."));
        Serial.println(F("[ACTUATORS:SAFETY] Both relay coils are HARDWARE-LOCKED OFF until electrical verification."));
    } else {
        Serial.println(F("[ACTUATORS:SAFETY] WARNING: Master relay output is ENABLED. Thermal protection active."));
    }

    Serial.printf("[ACTUATORS:SAFETY] CH1 Peltier Relay (GPIO %d): %s\n",
                  PIN_RELAY_COOLING,
                  (ENABLE_RELAY_OUTPUT && ENABLE_PELTIER_OUTPUT) ? "OUTPUT ACTIVE" : "LOCKED OFF (Verification pending)");

    Serial.printf("[ACTUATORS:SAFETY] CH2 Normal Fan Relay (GPIO %d): %s\n",
                  PIN_RELAY_FAN,
                  (ENABLE_RELAY_OUTPUT && ENABLE_FAN_OUTPUT) ? "OUTPUT ACTIVE" : "LOCKED OFF (Verification pending)");

    // Startup chirp
    beep(80);
}

void ActuatorsManager::setCoolingRelay(bool enabled) {
    if (enabled) {
        if (!ENABLE_RELAY_OUTPUT || !ENABLE_PELTIER_OUTPUT) {
            _coolingActive = false;
            digitalWrite(PIN_RELAY_COOLING, RELAY_INACTIVE_LEVEL);
            return;
        }
        _coolingActive = true;
        digitalWrite(PIN_RELAY_COOLING, RELAY_ACTIVE_LEVEL);
    } else {
        _coolingActive = false;
        digitalWrite(PIN_RELAY_COOLING, RELAY_INACTIVE_LEVEL);
    }
}

void ActuatorsManager::setNormalFanRelay(bool enabled) {
    if (enabled) {
        if (!ENABLE_RELAY_OUTPUT || !ENABLE_FAN_OUTPUT) {
            _fanActive = false;
            digitalWrite(PIN_RELAY_FAN, RELAY_INACTIVE_LEVEL);
            return;
        }
        _fanActive = true;
        digitalWrite(PIN_RELAY_FAN, RELAY_ACTIVE_LEVEL);
    } else {
        _fanActive = false;
        digitalWrite(PIN_RELAY_FAN, RELAY_INACTIVE_LEVEL);
    }
}

void ActuatorsManager::beep(uint16_t durationMs, uint16_t freqHz) {
    if (freqHz > 0) {
        tone(PIN_BUZZER, freqHz, durationMs);
    } else {
        digitalWrite(PIN_BUZZER, HIGH);
    }
    _beepEndTime = millis() + durationMs;
    _beeping = true;
}

void ActuatorsManager::triggerTapBeep() {
    // Immediate, crisp feedback on physical card tap (2700Hz, 80ms)
    beep(80, BUZZER_FREQ_HZ);
}

void ActuatorsManager::triggerRfidBeep() {
    // Upbeat high confirmation chirp when cloud confirms verified medicine (3100Hz, 120ms)
    beep(120, 3100);
}

void ActuatorsManager::triggerInvalidRfidAlert() {
    // Distinct double warning chirp and alert LED flash for unregistered/invalid tag
    digitalWrite(PIN_LED_ALERT, HIGH);
    if (BUZZER_FREQ_HZ > 0) {
        tone(PIN_BUZZER, 1200, 100);
    } else {
        digitalWrite(PIN_BUZZER, HIGH);
    }
    delay(100);
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);
    delay(70);
    if (BUZZER_FREQ_HZ > 0) {
        tone(PIN_BUZZER, 1200, 160);
    } else {
        digitalWrite(PIN_BUZZER, HIGH);
    }
    delay(160);
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);
    digitalWrite(PIN_LED_ALERT, LOW);
}

void ActuatorsManager::triggerStockAddedBeep() {
    // Cheerful ascending confirmation chime: two distinct pleasant chirps
    digitalWrite(PIN_LED_NORMAL, HIGH);
    if (BUZZER_FREQ_HZ > 0) {
        tone(PIN_BUZZER, 2400, 70);
    } else {
        digitalWrite(PIN_BUZZER, HIGH);
    }
    delay(70);
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);
    delay(60);
    if (BUZZER_FREQ_HZ > 0) {
        tone(PIN_BUZZER, 3200, 100);
    } else {
        digitalWrite(PIN_BUZZER, HIGH);
    }
    delay(100);
    noTone(PIN_BUZZER);
    digitalWrite(PIN_BUZZER, LOW);
    digitalWrite(PIN_LED_NORMAL, LOW);
}

void ActuatorsManager::update(const CompartmentReading& normal,
                              const CompartmentReading& cold,
                              SensorHealthStatus health,
                              bool doorAlarmActive) {
    uint32_t now = millis();

    // 1. Handle non-blocking single beep timer
    if (_beeping && (now >= _beepEndTime)) {
        noTone(PIN_BUZZER);
        digitalWrite(PIN_BUZZER, LOW);
        _beeping = false;
    }

    // 2. Dual-Channel Thermal & Watchdog Logic
    updateThermalControl(normal, cold, health);

    // 3. Alert & Indicator Status
    bool tempAlert = (cold.valid && (cold.temperature > COLD_TEMP_MAX_C || cold.temperature < COLD_TEMP_MIN_C)) ||
                     (normal.valid && (normal.temperature > NORMAL_TEMP_MAX_C || normal.temperature < NORMAL_TEMP_MIN_C));
    bool faultAlert = (health == SENSOR_FAULT);
    bool overallAlert = tempAlert || faultAlert || doorAlarmActive;

    updateLeds(!overallAlert, overallAlert);

    // 4. Door Alarm / Emergency Buzzer
    updateBuzzer(doorAlarmActive);
}

void ActuatorsManager::updateThermalControl(const CompartmentReading& normal,
                                          const CompartmentReading& cold,
                                          SensorHealthStatus health) {
    uint32_t now = millis();

    // -------------------------------------------------------------------------
    // 1. Cold Compartment Cooling Watchdog & Thermostat (Channel 1 / GPIO 26)
    // -------------------------------------------------------------------------
    // HARD FAILSAFE 1: If cold sensor is faulted, invalid, or reading an implausible temperature,
    // immediately cut cooling demand and hardware output to prevent freezing insulin/biologics.
    bool coldSensorSafe = cold.valid && (health != SENSOR_FAULT) &&
                          (cold.temperature >= -20.0f && cold.temperature <= 60.0f);

    if (!coldSensorSafe) {
        if (_coolingDemanded || _coolingActive) {
            Serial.println(F("[ACTUATORS:FAILSAFE] Cold sensor invalid/faulted! Cutting cooling relay immediately."));
        }
        _coolingDemanded = false;
        setCoolingRelay(false);
    } else {
        // Thermostat Hysteresis for Cold Storage (Target: 2.0C - 8.0C)
        // Turn ON cooling when temp rises above COLD_COOLING_ON_TEMP_C (6.5C)
        // Turn OFF cooling when temp drops below COLD_COOLING_OFF_TEMP_C (3.5C)
        // Anti-short-cycle delay: minimum RELAY_COOLING_MIN_CYCLE_MS (60s)
        if (now - _lastCoolingStateChange >= RELAY_COOLING_MIN_CYCLE_MS) {
            if (!_coolingDemanded && (cold.temperature > COLD_COOLING_ON_TEMP_C)) {
                _coolingDemanded = true;
                _lastCoolingStateChange = now;
                setCoolingRelay(true);
                Serial.printf("[ACTUATORS:CH1] Cold temp (%.1fC) > %.1fC -> Cooling DEMAND ON (Hardware output: %s)\n",
                              cold.temperature, COLD_COOLING_ON_TEMP_C, _coolingActive ? "ACTIVE" : "LOCKED_OFF");
            } else if (_coolingDemanded && (cold.temperature < COLD_COOLING_OFF_TEMP_C)) {
                _coolingDemanded = false;
                _lastCoolingStateChange = now;
                setCoolingRelay(false);
                Serial.printf("[ACTUATORS:CH1] Cold temp (%.1fC) < %.1fC -> Cooling DEMAND OFF\n",
                              cold.temperature, COLD_COOLING_OFF_TEMP_C);
            }
        }
    }

    // -------------------------------------------------------------------------
    // 2. Normal Compartment Fan Watchdog & Thermostat (Channel 2 / GPIO 13)
    // -------------------------------------------------------------------------
    // HARD FAILSAFE 2: If normal sensor is faulted, invalid, or implausible, turn off fan.
    bool normalSensorSafe = normal.valid && (health != SENSOR_FAULT) &&
                            (normal.temperature >= -10.0f && normal.temperature <= 65.0f);

    if (!normalSensorSafe) {
        if (_fanDemanded || _fanActive) {
            Serial.println(F("[ACTUATORS:FAILSAFE] Normal sensor invalid/faulted! Cutting fan relay immediately."));
        }
        _fanDemanded = false;
        setNormalFanRelay(false);
    } else {
        // Ventilation Hysteresis for Normal Compartment (Target: 15.0C - 25.0C)
        // Turn ON fan when temp rises above NORMAL_FAN_ON_TEMP_C (24.0C)
        // Turn OFF fan when temp drops below NORMAL_FAN_OFF_TEMP_C (22.5C)
        // Anti-short-cycle delay: minimum RELAY_FAN_MIN_CYCLE_MS (15s)
        if (now - _lastFanStateChange >= RELAY_FAN_MIN_CYCLE_MS) {
            if (!_fanDemanded && (normal.temperature > NORMAL_FAN_ON_TEMP_C)) {
                _fanDemanded = true;
                _lastFanStateChange = now;
                setNormalFanRelay(true);
                Serial.printf("[ACTUATORS:CH2] Normal temp (%.1fC) > %.1fC -> Fan DEMAND ON (Hardware output: %s)\n",
                              normal.temperature, NORMAL_FAN_ON_TEMP_C, _fanActive ? "ACTIVE" : "LOCKED_OFF");
            } else if (_fanDemanded && (normal.temperature < NORMAL_FAN_OFF_TEMP_C)) {
                _fanDemanded = false;
                _lastFanStateChange = now;
                setNormalFanRelay(false);
                Serial.printf("[ACTUATORS:CH2] Normal temp (%.1fC) < %.1fC -> Fan DEMAND OFF\n",
                              normal.temperature, NORMAL_FAN_OFF_TEMP_C);
            }
        }
    }
}

void ActuatorsManager::updateLeds(bool normalOk, bool alertActive) {
    uint32_t now = millis();

    // Heartbeat LED (Green): pulses every 1 second when healthy
    if (normalOk) {
        if (now - _lastHeartbeatTime >= 1000) {
            _lastHeartbeatTime = now;
            _heartbeatState = !_heartbeatState;
            digitalWrite(PIN_LED_NORMAL, _heartbeatState ? HIGH : LOW);
        }
    } else {
        digitalWrite(PIN_LED_NORMAL, LOW);
    }

    // Alert LED (Red): flashes at 2Hz if alert condition exists
    if (alertActive) {
        static uint32_t lastAlertFlash = 0;
        static bool alertState = false;
        if (now - lastAlertFlash >= 250) {
            lastAlertFlash = now;
            alertState = !alertState;
            digitalWrite(PIN_LED_ALERT, alertState ? HIGH : LOW);
        }
    } else {
        digitalWrite(PIN_LED_ALERT, LOW);
    }
}

void ActuatorsManager::updateBuzzer(bool doorAlarmActive) {
    uint32_t now = millis();

    // If door left open > 60s, beep every 500ms
    if (doorAlarmActive && !_beeping) {
        if (now - _lastAlarmBeepTime >= 500) {
            _lastAlarmBeepTime = now;
            _alarmBeepState = !_alarmBeepState;
            if (_alarmBeepState) {
                if (BUZZER_FREQ_HZ > 0) {
                    tone(PIN_BUZZER, 2200, 250);
                } else {
                    digitalWrite(PIN_BUZZER, HIGH);
                }
            } else {
                noTone(PIN_BUZZER);
                digitalWrite(PIN_BUZZER, LOW);
            }
        }
    } else if (!doorAlarmActive && _alarmBeepState && !_beeping) {
        _alarmBeepState = false;
        noTone(PIN_BUZZER);
        digitalWrite(PIN_BUZZER, LOW);
    }
}
