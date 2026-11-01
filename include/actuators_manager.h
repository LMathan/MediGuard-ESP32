#ifndef MEDIGUARD_ACTUATORS_MANAGER_H
#define MEDIGUARD_ACTUATORS_MANAGER_H

#include <Arduino.h>
#include "config.h"
#include "types.h"

class ActuatorsManager {
public:
    ActuatorsManager();
    void begin();
    void update(const CompartmentReading& normal,
                const CompartmentReading& cold,
                SensorHealthStatus health,
                bool doorAlarmActive);

    void beep(uint16_t durationMs = 80, uint16_t freqHz = 2700);
    void triggerTapBeep();
    void triggerRfidBeep();
    void triggerInvalidRfidAlert();
    void triggerStockAddedBeep();

    // Independent Relay Control Functions
    void setCoolingRelay(bool enabled);
    void setNormalFanRelay(bool enabled);

    // Commanded hardware output states (strictly false when safety locked or relay de-energized)
    bool isCoolingActive() const { return _coolingActive; }
    bool isFanActive() const { return _fanActive; }

    // Logical thermal demand states (true if sensor reading demands cooling or ventilation)
    bool isCoolingDemanded() const { return _coolingDemanded; }
    bool isFanDemanded() const { return _fanDemanded; }

private:
    bool _coolingActive;       // Commanded hardware state of Relay CH1 (Peltier)
    bool _fanActive;           // Commanded hardware state of Relay CH2 (Fan)
    bool _coolingDemanded;     // Algorithmic thermal demand for cold cooling
    bool _fanDemanded;         // Algorithmic thermal demand for normal fan

    uint32_t _beepEndTime;
    bool _beeping;

    uint32_t _lastHeartbeatTime;
    bool _heartbeatState;

    uint32_t _lastAlarmBeepTime;
    bool _alarmBeepState;

    uint32_t _lastCoolingStateChange;
    uint32_t _lastFanStateChange;

    void updateThermalControl(const CompartmentReading& normal,
                              const CompartmentReading& cold,
                              SensorHealthStatus health);
    void updateLeds(bool normalOk, bool alertActive);
    void updateBuzzer(bool doorAlarmActive);
};

#endif // MEDIGUARD_ACTUATORS_MANAGER_H
