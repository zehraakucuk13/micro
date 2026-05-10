#include "web_dashboard.h"

#include <WebServer.h>
#include <WiFi.h>

#include "logger.h"

namespace {
WebServer server(80);
SystemData *systemData = nullptr;

String webNotice;

String htmlEscape(const String &value) {
  String escaped;
  escaped.reserve(value.length() + 8);
  for (uint16_t i = 0; i < value.length(); i++) {
    const char c = value[i];
    switch (c) {
      case '&': escaped += F("&amp;"); break;
      case '<': escaped += F("&lt;"); break;
      case '>': escaped += F("&gt;"); break;
      case '"': escaped += F("&quot;"); break;
      case '\'': escaped += F("&#39;"); break;
      default: escaped += c; break;
    }
  }
  return escaped;
}

bool parseBoundedFloat(const String &raw, float minValue, float maxValue, float &outValue) {
  if (raw.length() == 0) {
    return false;
  }

  char *endPtr = nullptr;
  const float parsed = strtof(raw.c_str(), &endPtr);
  if (endPtr == raw.c_str() || *endPtr != '\0') {
    return false;
  }

  if (parsed < minValue || parsed > maxValue) {
    return false;
  }

  outValue = parsed;
  return true;
}

void redirectToRoot() {
  server.sendHeader("Location", "/", true);
  server.send(303, "text/plain", "");
}

String formatFloatOrDash(float value, const char *unit, bool valid) {
  if (!valid) {
    return String("--") + unit;
  }

  char buffer[20];
  snprintf(buffer, sizeof(buffer), "%.1f%s", value, unit);
  return String(buffer);
}

void handleRoot() {
  if (systemData == nullptr) {
    server.send(503, "text/plain", "System data unavailable");
    return;
  }

  const SystemData &data = *systemData;

  String html;
  html.reserve(13500);
  html += F("<!doctype html><html><head><meta charset='utf-8'>");
  html += F("<meta name='viewport' content='width=device-width, initial-scale=1'>");
  html += F("<title>Calibration Cabinet</title>");
  html += F("<style>*{box-sizing:border-box}body{margin:0;background:#0f1012;color:#f2f2f0;font-family:Arial,Helvetica,sans-serif;letter-spacing:0}");
  html += F(".shell{width:min(1180px,calc(100% - 32px));margin:0 auto;padding:22px 0 28px}.topbar{display:flex;align-items:center;justify-content:space-between;gap:16px;padding:14px 0 18px;border-bottom:1px solid #34373d}");
  html += F(".brand{display:flex;align-items:center;gap:12px;min-width:0}.mark{display:grid;width:42px;height:42px;place-items:center;border:1px solid #34373d;border-radius:8px;background:#202327;color:#f2f2f0;font-size:16px;font-weight:800}");
  html += F("h1{margin:0;font-size:22px;line-height:1.15;font-weight:800}.subtitle{margin-top:4px;color:#a7a7a2;font-size:13px}.status-pill{display:inline-flex;align-items:center;gap:9px;padding:9px 12px;border:1px solid #34373d;border-radius:999px;background:#181a1d;color:#f2f2f0;font-size:13px;font-weight:800;white-space:nowrap}");
  html += F(".status-dot{width:8px;height:8px;border-radius:999px;background:#f2f2f0;box-shadow:0 0 0 4px rgba(242,242,240,.08)}.layout{display:grid;grid-template-columns:minmax(0,1.2fr) minmax(320px,.8fr);gap:16px;margin-top:18px}");
  html += F(".metrics{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}.card{background:#181a1d;border:1px solid #292c31;border-radius:8px;box-shadow:0 18px 45px rgba(0,0,0,.28)}");
  html += F(".metric{min-height:158px;padding:16px;display:flex;flex-direction:column;justify-content:space-between}.metric.featured{background:#eeeeea;color:#111;border-color:#eeeeea}.label{color:#a7a7a2;font-size:12px;font-weight:800;letter-spacing:.06em;text-transform:uppercase}.featured .label{color:#555550}");
  html += F(".value{margin-top:13px;font-size:44px;line-height:1;font-weight:800;font-variant-numeric:tabular-nums}.unit{font-size:20px;font-weight:800;color:currentColor;opacity:.78}.small-row{display:flex;align-items:center;justify-content:space-between;gap:10px;padding-top:13px;border-top:1px solid rgba(160,160,155,.28);color:inherit;font-size:13px}.small-row span{color:inherit;opacity:.66}");
  html += F(".panel{padding:16px}.panel-title{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:14px}h2{margin:0;font-size:16px;line-height:1.2}.state{padding:18px;background:#23262b;border:1px solid #34373d;border-radius:8px;box-shadow:0 18px 45px rgba(0,0,0,.28)}");
  html += F(".state-value{margin-top:9px;font-size:34px;font-weight:800}.alarm{color:#f2f2f0}.message{margin:12px 0 0;color:#a7a7a2;font-size:14px;line-height:1.45}.notice{margin-top:12px;padding:11px 12px;border:1px solid #34373d;border-radius:8px;background:#202327;color:#f2f2f0;font-size:14px;font-weight:800}");
  html += F(".status-grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px;margin-top:12px}.mini{padding:11px;border:1px solid #292c31;border-radius:8px;background:#202327}.mini-name{color:#a7a7a2;font-size:11px;font-weight:800;letter-spacing:.06em;text-transform:uppercase}.mini-value{margin-top:7px;font-size:15px;font-weight:800}.mini-sub{margin-top:5px;color:#74746f;font-size:12px;font-weight:800}.chip{display:inline-flex;align-items:center;gap:7px}.chip:before{content:'';width:7px;height:7px;border-radius:999px;background:currentColor;opacity:.9}");
  html += F("form{display:grid;gap:12px}.field label{display:block;margin-bottom:6px;color:#a7a7a2;font-size:12px;font-weight:800;letter-spacing:.06em;text-transform:uppercase}input{width:100%;height:46px;border:1px solid #34373d;border-radius:8px;background:#101113;color:#f2f2f0;font-size:18px;font-weight:800;padding:0 12px;outline:none}");
  html += F("button{width:100%;height:46px;border:1px solid #eeeeea;border-radius:8px;background:#eeeeea;color:#111;font-size:15px;font-weight:800}.logs{margin-top:16px;overflow:hidden}table{width:100%;border-collapse:collapse;background:#181a1d}th{background:#202327;color:#a7a7a2;font-size:12px;letter-spacing:.06em;text-transform:uppercase}th,td{padding:11px 12px;border-bottom:1px solid #292c31;text-align:left;font-size:14px}td:first-child{width:120px;color:#74746f;font-weight:800;font-variant-numeric:tabular-nums}tr:last-child td{border-bottom:0}");
  html += F("@media(max-width:820px){.layout,.metrics,.status-grid{grid-template-columns:1fr}.topbar{display:grid;align-items:start}.value{font-size:38px}}</style>");
  html += F("<script>setTimeout(function(){if(!document.querySelector('input:focus'))location.reload();},");
  html += String(WEB_REFRESH_INTERVAL_SECONDS * 1000UL);
  html += F(");</script></head><body><main class='shell'>");
  html += F("<header class='topbar'><div class='brand'><div class='mark'>TC</div><div><h1>Thermometer Calibration Cabinet</h1><div class='subtitle'>ESP32 calibration chamber monitoring</div></div></div>");
  html += F("<div class='status-pill'><span class='status-dot'></span>");
  html += htmlEscape(String(stateToString(data.state)));
  html += F("</div></header><section class='layout'><div><div class='metrics'>");

  html += F("<article class='card metric featured'><div><div class='label'>Temperature</div><div class='value'>");
  html += htmlEscape(formatFloatOrDash(data.currentTemperatureC, " C", data.hasValidSensorReading));
  html += F("</div></div><div class='small-row'><span>Target</span><strong>");
  html += String(data.temperatureSetpointC, 0);
  html += F(" C</strong></div></article>");

  html += F("<article class='card metric'><div><div class='label'>Humidity</div><div class='value'>");
  html += htmlEscape(formatFloatOrDash(data.currentHumidityRh, "%", data.hasValidSensorReading));
  html += F("</div></div><div class='small-row'><span>Target</span><strong>");
  html += String(data.humiditySetpointRh, 0);
  html += F("%</strong></div></article>");

  html += F("<article class='card metric'><div><div class='label'>Temperature Setpoint</div><div class='value'>");
  html += String(data.temperatureSetpointC, 0);
  html += F(" <span class='unit'>C</span></div></div><div class='small-row'><span>Safe range</span><strong>0-50 C</strong></div></article>");

  html += F("<article class='card metric'><div><div class='label'>Humidity Setpoint</div><div class='value'>");
  html += String(data.humiditySetpointRh, 0);
  html += F("<span class='unit'>%</span></div></div><div class='small-row'><span>Safe range</span><strong>20-100%</strong></div></article></div>");

  html += F("<section class='card panel' style='margin-top:16px'><div class='panel-title'><h2>Actuator Status</h2></div><div class='status-grid'>");
  html += F("<div class='mini'><div class='mini-name'>Heater</div><div class='mini-value chip'>");
  html += data.heaterActive ? F("ON") : F("OFF");
  html += F("</div><div class='mini-sub'>Current: ");
  html += String(data.heaterPower);
  html += F(" PWM</div><div class='mini-sub'>Range: ");
  html += String(HEATER_PID_MIN_POWER);
  html += F("-");
  html += String(HEATER_ON_POWER);
  html += F(" PWM</div></div><div class='mini'><div class='mini-name'>Peltier</div><div class='mini-value chip'>");
  html += data.peltierActive ? F("ON") : F("OFF");
  html += F("</div><div class='mini-sub'>Current: ");
  html += String(data.peltierPower);
  html += F(" PWM</div><div class='mini-sub'>Range: ");
  html += String(PELTIER_PID_MIN_POWER);
  html += F("-");
  html += String(PELTIER_ON_POWER);
  html += F(" PWM</div></div><div class='mini'><div class='mini-name'>Mist Maker</div><div class='mini-value chip'>");
  html += data.humidifierActive ? F("ON") : F("OFF");
  html += F("</div><div class='mini-sub'>Current: ");
  html += String(data.humidifierPower);
  html += F(" PWM</div><div class='mini-sub'>Range: ");
  html += String(HUMIDIFIER_PID_MIN_POWER);
  html += F("-");
  html += String(HUMIDIFIER_ON_POWER);
  html += F(" PWM</div></div><div class='mini'><div class='mini-name'>Circulation Fan</div><div class='mini-value chip'>");
  if (data.fanSpeed == FAN_OFF) {
    html += F("OFF");
  } else if (data.fanSpeed >= FAN_HIGH_DRYING) {
    html += F("HIGH");
  } else {
    html += F("LOW");
  }
  html += F("</div><div class='mini-sub'>Current: ");
  html += String(data.fanSpeed);
  html += F(" PWM</div></div></div></section>");

  html += F("<section class='card logs'><div class='panel-title panel'><h2>Last 10 Log Entries</h2></div><table><tr><th>Time</th><th>Message</th></tr>");
  const uint8_t count = loggerCount();
  for (uint8_t i = 0; i < count; i++) {
    const LogEntry entry = loggerGet(i);
    html += F("<tr><td>");
    html += htmlEscape(loggerFormatTimestamp(entry.secondsSinceBoot));
    html += F("</td><td>");
    html += htmlEscape(entry.message);
    html += F("</td></tr>");
  }
  html += F("</table></section></div><aside>");

  html += F("<section class='state'><div class='label'>Current State</div><div class='state-value ");
  html += data.alarmActive ? F("alarm") : F("");
  html += F("'>");
  html += htmlEscape(String(stateToString(data.state)));
  if (data.alarmActive) {
    html += F(" - ");
    html += htmlEscape(String(alarmReasonToString(data.alarmReason)));
  }
  html += F("</div><p class='message'>");
  html += htmlEscape(data.lastMessage);
  if (!data.controlEnabled && !data.alarmActive) {
    html += F("<br>Control waiting for setpoint input");
  }
  html += F("</p></section>");

  html += F("<section class='card panel' style='margin-top:12px'><div class='panel-title'><h2>Safety</h2></div><div class='status-grid'>");
  html += F("<div class='mini'><div class='mini-name'>Sensor</div><div class='mini-value chip'>");
  html += data.sensorFaultActive ? F("FAULT") : F("OK");
  html += F("</div></div><div class='mini'><div class='mini-name'>Alarm</div><div class='mini-value chip'>");
  if (data.alarmActive) {
    html += htmlEscape(String(alarmReasonToString(data.alarmReason)));
  } else {
    html += F("NONE");
  }
  html += F("</div></div><div class='mini'><div class='mini-name'>Overtemp</div><div class='mini-value chip'>");
  html += data.overTemperatureActive ? F("ACTIVE") : F("CLEAR");
  html += F("</div></div><div class='mini'><div class='mini-name'>Control</div><div class='mini-value chip'>");
  html += data.controlEnabled ? F("RUNNING") : F("WAITING");
  html += F("</div></div></div></section>");

  if (webNotice.length() > 0) {
    html += F("<div class='notice'>");
    html += htmlEscape(webNotice);
    html += F("</div>");
  }

  html += F("<section class='card panel' style='margin-top:12px'><div class='panel-title'><h2>Setpoints</h2></div>");
  html += F("<form method='POST' action='/setpoints'><div class='field'>");
  html += F("<label for='temp'>Temperature setpoint</label>");
  html += F("<input id='temp' name='temp' inputmode='decimal' type='number' min='");
  html += String(MIN_TEMPERATURE_SETPOINT_C, 0);
  html += F("' max='");
  html += String(MAX_TEMPERATURE_SETPOINT_C, 0);
  html += F("' step='1' value='");
  html += String(data.temperatureSetpointC, 0);
  html += F("'></div><div class='field'>");
  html += F("<label for='humidity'>Humidity setpoint</label>");
  html += F("<input id='humidity' name='humidity' inputmode='decimal' type='number' min='");
  html += String(MIN_HUMIDITY_SETPOINT_RH, 0);
  html += F("' max='");
  html += String(MAX_HUMIDITY_SETPOINT_RH, 0);
  html += F("' step='1' value='");
  html += String(data.humiditySetpointRh, 0);
  html += F("'>");
  html += F("</div><button type='submit'>Update Setpoints</button></form></section></aside></section></main></body></html>");

  server.send(200, "text/html", html);
}

void handleSetpoints() {
  if (systemData == nullptr) {
    server.send(503, "text/plain", "System data unavailable");
    return;
  }

  SystemData &data = *systemData;
  float newTemperature = data.temperatureSetpointC;
  float newHumidity = data.humiditySetpointRh;

  const bool tempOk = parseBoundedFloat(server.arg("temp"),
                                        MIN_TEMPERATURE_SETPOINT_C,
                                        MAX_TEMPERATURE_SETPOINT_C,
                                        newTemperature);
  const bool humidityOk = parseBoundedFloat(server.arg("humidity"),
                                            MIN_HUMIDITY_SETPOINT_RH,
                                            MAX_HUMIDITY_SETPOINT_RH,
                                            newHumidity);

  if (!tempOk || !humidityOk) {
    webNotice = "Invalid web setpoint rejected";
    loggerAdd(data, webNotice);
    redirectToRoot();
    return;
  }

  data.temperatureSetpointC = newTemperature;
  data.humiditySetpointRh = newHumidity;
  data.controlEnabled = true;
  webNotice = "Web setpoints updated";
  loggerAdd(data, "Web SP T:" + String(newTemperature, 0) +
                 "C H:" + String(newHumidity, 0) + "%");
  redirectToRoot();
}
}

void webDashboardInit(SystemData &data) {
  systemData = &data;

  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASSWORD);

  server.on("/", handleRoot);
  server.on("/setpoints", HTTP_POST, handleSetpoints);
  server.begin();

  IPAddress ip = WiFi.softAPIP();
  loggerAdd(data, "AP " + ip.toString());
}

void webDashboardHandle() {
  server.handleClient();
}
