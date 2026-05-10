#include "controller.h"

#include <math.h>

#include "actuators.h"
#include "alarm.h"

namespace {
uint8_t maxFanSpeed(uint8_t current, uint8_t candidate) {
  return candidate > current ? candidate : current;
}

float clampFloat(float value, float minValue, float maxValue) {
  if (value < minValue) {
    return minValue;
  }
  if (value > maxValue) {
    return maxValue;
  }
  return value;
}

uint8_t boundedPidPower(float pidMagnitude,
                        uint8_t minimumPower,
                        uint8_t maximumPower) {
  const float bounded = clampFloat(pidMagnitude,
                                   static_cast<float>(minimumPower),
                                   static_cast<float>(maximumPower));
  return static_cast<uint8_t>(bounded);
}

float calculateTemperaturePid(SystemData &data, float deltaSeconds) {
  static float integral = 0.0F;
  static float previousError = 0.0F;
  static bool hasPreviousError = false;

  const float error = data.temperatureSetpointC - data.currentTemperatureC;
  integral += error * deltaSeconds;
  integral = clampFloat(integral,
                        -TEMPERATURE_PID_INTEGRAL_LIMIT,
                        TEMPERATURE_PID_INTEGRAL_LIMIT);

  const float derivative = hasPreviousError && deltaSeconds > 0.0F
                               ? (error - previousError) / deltaSeconds
                               : 0.0F;
  previousError = error;
  hasPreviousError = true;

  return static_cast<float>(TEMPERATURE_PID_KP) * error +
         static_cast<float>(TEMPERATURE_PID_KI) * integral +
         static_cast<float>(TEMPERATURE_PID_KD) * derivative;
}

float calculateHumidityPid(SystemData &data, float deltaSeconds) {
  static float integral = 0.0F;
  static float previousError = 0.0F;
  static bool hasPreviousError = false;

  const float error = data.humiditySetpointRh - data.currentHumidityRh;
  integral += error * deltaSeconds;
  integral = clampFloat(integral,
                        -HUMIDITY_PID_INTEGRAL_LIMIT,
                        HUMIDITY_PID_INTEGRAL_LIMIT);

  const float derivative = hasPreviousError && deltaSeconds > 0.0F
                               ? (error - previousError) / deltaSeconds
                               : 0.0F;
  previousError = error;
  hasPreviousError = true;

  return static_cast<float>(HUMIDITY_PID_KP) * error +
         static_cast<float>(HUMIDITY_PID_KI) * integral +
         static_cast<float>(HUMIDITY_PID_KD) * derivative;
}

void applyAlarmOutputs(SystemData &data) {
  data.state = ALARM;
  disableUnsafeActuators(data);
  setBuzzer(data, true);

  if (data.overTemperatureActive) {
    setFanSpeed(data, FAN_HIGH_COOLING);
    setCoolingFanSpeed(data, COOLING_FAN_ON);
  } else {
    setFanSpeed(data, FAN_ALARM_SENSOR);
    setCoolingFanSpeed(data, COOLING_FAN_OFF);
  }
}
}

void controllerInit(SystemData &data) {
  data.state = IDLE;
  data.overTemperatureActive = false;
}

void controllerUpdate(SystemData &data) {
  static unsigned long lastControlMs = 0;
  const unsigned long now = millis();

  if (now - lastControlMs < CONTROL_LOOP_INTERVAL_MS) {
    return;
  }
  const unsigned long elapsedMs = now - lastControlMs;
  lastControlMs = now;

  data.overTemperatureActive =
      data.hasValidSensorReading &&
      data.currentTemperatureC > OVER_TEMPERATURE_THRESHOLD_C;

  if (data.alarmActive) {
    applyAlarmOutputs(data);
    return;
  }

  if (data.sensorFaultActive ||
      data.consecutiveSensorFailures >= SENSOR_FAILURE_LIMIT) {
    data.sensorFaultActive = true;
    alarmSet(data, ALARM_SENSOR_ERROR, "Sensor Error");
    applyAlarmOutputs(data);
    return;
  }

  if (data.overTemperatureActive) {
    alarmSet(data, ALARM_OVERTEMP, "Overtemp");
    applyAlarmOutputs(data);
    return;
  }

  if (!data.hasValidSensorReading) {
    data.state = IDLE;
    disableUnsafeActuators(data);
    setFanSpeed(data, FAN_OFF);
    setCoolingFanSpeed(data, COOLING_FAN_OFF);
    setBuzzer(data, false);
    return;
  }

  if (!data.controlEnabled) {
    data.state = IDLE;
    disableUnsafeActuators(data);
    setFanSpeed(data, FAN_OFF);
    setCoolingFanSpeed(data, COOLING_FAN_OFF);
    setBuzzer(data, false);
    return;
  }

  data.state = EVALUATING;

  const bool needsHeating =
      data.currentTemperatureC < data.temperatureSetpointC - TEMPERATURE_TOLERANCE_C;
  const bool needsCooling =
      data.currentTemperatureC > data.temperatureSetpointC + TEMPERATURE_TOLERANCE_C;
  const bool needsHumidifying =
      data.currentHumidityRh < data.humiditySetpointRh - HUMIDITY_TOLERANCE_RH;
  const bool needsDrying =
      data.currentHumidityRh > data.humiditySetpointRh + HUMIDITY_TOLERANCE_RH;

  uint8_t heaterPower = 0;
  uint8_t peltierPower = 0;
  uint8_t humidifierPower = 0;
  uint8_t fanSpeed = FAN_OFF;
  uint8_t coolingFanSpeed = COOLING_FAN_OFF;
  SystemState dominantState = STABLE;
  const float temperaturePidOutput = (needsHeating || needsCooling)
                                         ? calculateTemperaturePid(data, elapsedMs / 1000.0F)
                                         : 0.0F;
  const float temperaturePidMagnitude = fabs(temperaturePidOutput);
  const float humidityPidOutput = needsHumidifying
                                      ? calculateHumidityPid(data, elapsedMs / 1000.0F)
                                      : 0.0F;
  const float humidityPidMagnitude = fabs(humidityPidOutput);

  if (needsHeating) {
    heaterPower = boundedPidPower(temperaturePidMagnitude,
                                  HEATER_PID_MIN_POWER,
                                  HEATER_ON_POWER);
    peltierPower = 0;
    fanSpeed = maxFanSpeed(fanSpeed, FAN_LOW_CIRCULATION);
    dominantState = HEATING;
  } else if (needsCooling) {
    peltierPower = boundedPidPower(temperaturePidMagnitude,
                                   PELTIER_PID_MIN_POWER,
                                   PELTIER_ON_POWER);
    heaterPower = 0;
    fanSpeed = maxFanSpeed(fanSpeed, FAN_HIGH_COOLING);
    coolingFanSpeed = COOLING_FAN_ON;
    dominantState = COOLING;
  }

  if (needsHumidifying) {
    humidifierPower = boundedPidPower(humidityPidMagnitude,
                                      HUMIDIFIER_PID_MIN_POWER,
                                      HUMIDIFIER_ON_POWER);
    fanSpeed = maxFanSpeed(fanSpeed, FAN_LOW_CIRCULATION);
    if (dominantState == STABLE) {
      dominantState = HUMIDIFYING;
    }
  } else if (needsDrying) {
    humidifierPower = 0;
    fanSpeed = maxFanSpeed(fanSpeed, FAN_HIGH_DRYING);
    if (dominantState == STABLE) {
      dominantState = DRYING;
    }
  }

  if (dominantState == STABLE) {
    fanSpeed = FAN_LOW_CIRCULATION;
  }

  setHeaterPower(data, heaterPower);
  setPeltierPower(data, peltierPower);
  setHumidifierPower(data, humidifierPower);
  setFanSpeed(data, fanSpeed);
  setCoolingFanSpeed(data, coolingFanSpeed);
  setBuzzer(data, false);
  data.state = dominantState;
}
