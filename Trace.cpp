/*
  Trace.cpp - Implementacion del registro de la ultima actividad.
*/

#include "Trace.h"
#include "Clock.h"
#include "Gateway.h"
#include "Log.h"
#include "Net.h"

#include <time.h>
#include <user_interface.h>     // rst_info

// En palabras de 4 bytes. Las primeras 32 las usa el arranque para la OTA.
#define RTC_MODULE_AT   64
#define RTC_RECORD_AT   65

#define MODULE_MAGIC    0x4C4C0000UL    // el modulo va en los 16 bits bajos
#define RECORD_MAGIC    0x4C4C5431UL

struct Record {
  uint32_t magic;
  uint32_t uptime;       // segundos
  uint32_t epoch;        // hora local (ver Clock.h), 0 = sin hora
  uint32_t connected;
  int32_t  routerAge;    // segundos, -1 = nunca contesto
  uint32_t radioResets;
  uint32_t check;
};

static uint32_t savedAt = 0;

// Lo que quedo de antes del reinicio.
static Record   last;
static uint32_t lastModule = 0;
static bool     haveLast   = false;

static uint32_t checkOf(const Record &r) {
  const uint32_t *w = (const uint32_t *)&r;
  uint32_t sum = 0;
  for (size_t i = 0; i < offsetof(Record, check) / 4; i++) {
    sum = sum * 31 + w[i];
  }
  return ~sum;
}

static const char *moduleText(uint32_t word) {
  static const char *const names[TRACE_COUNT] = {
    "arranque", "red", "OTA", "web", "llave", "sensor de luz",
    "sensor de clima", "hora", "controlador"
  };
  uint32_t id = word & 0xFFFF;
  if ((word & 0xFFFF0000UL) != MODULE_MAGIC || id >= TRACE_COUNT) {
    return "?";
  }
  return names[id];
}

void traceReport() {
  if (!haveLast) {
    return;              // viene de un corte de energia: no quedo nada
  }
  const Record &r = last;

  char when[20] = "sin hora";
  if (r.epoch != 0) {
    time_t t = (time_t)r.epoch;
    struct tm tm;
    gmtime_r(&t, &tm);
    strftime(when, sizeof(when), "%d/%m %H:%M:%S", &tm);
  }
  logPrintf("Antes del reinicio: activa hasta %s, modulo %s", when, moduleText(lastModule));
  logPrintf("  Prendida %lu s, WiFi %s", (unsigned long)r.uptime,
            r.connected ? "conectado" : "sin conexion");
  logPrintf("  Router hace %ld s, radio reiniciada %lu veces",
            (long)r.routerAge, (unsigned long)r.radioResets);

  const struct rst_info *info = ESP.getResetInfoPtr();
  if (info->reason == REASON_EXCEPTION_RST) {
    logPrintf("  Excepcion %lu en 0x%08lx, dato 0x%08lx", (unsigned long)info->exccause,
              (unsigned long)info->epc1, (unsigned long)info->excvaddr);
  }
}

void traceInit() {
  haveLast = ESP.rtcUserMemoryRead(RTC_RECORD_AT, (uint32_t *)&last, sizeof(last))
             && last.magic == RECORD_MAGIC && last.check == checkOf(last)
             && ESP.rtcUserMemoryRead(RTC_MODULE_AT, &lastModule, sizeof(lastModule));

  // Se borra: si la placa cae antes del primer segundo, no repetir lo viejo.
  Record none = {};
  ESP.rtcUserMemoryWrite(RTC_RECORD_AT, (uint32_t *)&none, sizeof(none));
  traceEnter(TRACE_SETUP);
}

void traceEnter(TraceModule module) {
  uint32_t word = MODULE_MAGIC | (uint32_t)module;
  ESP.rtcUserMemoryWrite(RTC_MODULE_AT, &word, sizeof(word));
}

void traceLoop() {
  uint32_t now = millis();
  if (now - savedAt < 1000) {
    return;
  }
  savedAt = now;

  Record r;
  r.magic       = RECORD_MAGIC;
  r.uptime      = (uint32_t)(micros64() / 1000000ULL);
  if (!clockEpoch(r.epoch)) {
    r.epoch = 0;
  }
  r.connected   = netIsConnected() ? 1 : 0;
  r.routerAge   = gatewayAge();
  r.radioResets = gatewayResets();
  r.check       = checkOf(r);
  ESP.rtcUserMemoryWrite(RTC_RECORD_AT, (uint32_t *)&r, sizeof(r));
}
