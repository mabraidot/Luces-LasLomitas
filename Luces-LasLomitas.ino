/*
  Luces exteriores - Las Lomitas

  Controlador automatico de luces sobre ESP8266 NodeMCU v1.
  La documentacion completa esta en README.md.

  Este archivo no tiene logica: solo llama a los *Init() y los *Loop(). Toda
  decision sobre el estado de la luz vive en LightController.
*/

#include "Config.h"
#include "Log.h"
#include "Trace.h"
#include "Relay.h"
#include "Button.h"
#include "Settings.h"
#include "LightSensor.h"
#include "Climate.h"
#include "LightController.h"
#include "Net.h"
#include "TimeSync.h"
#include "Ota.h"
#include "WebUi.h"

void setup() {
  /*
    Primero de todo, antes incluso de Serial.begin(): el bootloader ya corrio
    unos 250 ms con el pin indefinido, y lo unico que podemos hacer desde el
    software es acortar esa ventana lo mas posible.
  */
  relayInit();

  Serial.begin(115200);
  Serial.println();

  logInit();
  logPrintf("Luces exteriores - Las Lomitas");
  logPrintf("Arranque: %s", ESP.getResetReason().c_str());
  traceInit();

  // El orden importa: LightSensor y LightController leen ajustes, y el sensor
  // necesita su calibracion antes de dar el primer nivel.
  settingsLoad();
  lightSensorInit();
  buttonInit();
  lightControllerInit();
  climateInit();          // sin sensor espera 1 s, con el rele ya seguro

  netInit();              // no bloquea aunque no haya router
  otaInit();
  timeSyncInit();
  webUiInit();

  traceReport();          // al final: ver Trace.h
}

void loop() {
  // Sin un solo delay() aca. Cada modulo se autolimita con millis().
  // traceEnter() deja anotado en cual se colgo, si se cuelga.
  traceLoop();
  traceEnter(TRACE_NET);
  netLoop();
  traceEnter(TRACE_OTA);
  otaLoop();              // primero: una subida en curso manda
  traceEnter(TRACE_WEB);
  webUiLoop();
  traceEnter(TRACE_BUTTON);
  buttonLoop();
  traceEnter(TRACE_LIGHT);
  lightSensorLoop();
  traceEnter(TRACE_CLIMATE);
  climateLoop();
  traceEnter(TRACE_TIME);
  timeSyncLoop();         // pegado al controlador: ver TimeSync.h
  traceEnter(TRACE_CONTROL);
  lightControllerLoop();

  // La llave es una fuente de eventos manuales, nada mas: no toca el rele.
  if (buttonTakeEvent()) {
    lightControllerManualToggle();
  }
}
