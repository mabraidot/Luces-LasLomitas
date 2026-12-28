/*
  Settings.cpp - Implementacion de la configuracion persistente.
*/

#include "Settings.h"
#include "Config.h"
#include "Clock.h"
#include "Log.h"

#include <EEPROM.h>

#define SETTINGS_MAGIC    0x4C554304UL   // "LUC" + version de formato
#define SETTINGS_VERSION  3
#define SETTINGS_EEPROM   64             // reservado, con lugar para crecer

struct Stored {
  uint32_t     magic;
  uint16_t     version;
  uint16_t     crc;      // CRC-16 de 'data'
  SettingsData data;
};

/*
  Bloque del router conocido, en un lugar fijo despues de los ajustes. Los
  ajustes pueden crecer hasta ROUTER_OFFSET sin pisarlo.
*/
#define ROUTER_MAGIC   0x52545231UL   // "RTR1"
#define ROUTER_OFFSET  40

struct RouterStored {
  uint32_t magic;
  uint8_t  bssid[6];
  uint16_t crc;          // CRC-16 de 'bssid'
};

static_assert(sizeof(Stored) <= ROUTER_OFFSET, "los ajustes pisan el bloque del router");
static_assert(ROUTER_OFFSET + sizeof(RouterStored) <= SETTINGS_EEPROM,
              "el bloque del router no entra en la EEPROM reservada");

/*
  Largo de los datos en los formatos anteriores, para migrarlos. Sin esto,
  cambiar la version cargaria los valores por defecto y se perderia la
  calibracion del LDR, que es lo unico que no se puede reconstruir sin esperar
  al mediodia.

  Cada formato es el comienzo del siguiente, y lo que falta vale cero: el modo
  ausente apagado (version 2) y sin correccion del sensor (version 3). El byte
  de relleno de la version 2, siempre en cero, es el actual 'tempOffset'.
*/
#define SETTINGS_V1_LEN   14
#define SETTINGS_V2_LEN   16

static_assert(offsetof(SettingsData, absent) == SETTINGS_V1_LEN, "formato 1");
static_assert(offsetof(SettingsData, tempOffset) == SETTINGS_V2_LEN - 1, "formato 2");
static_assert(sizeof(SettingsData) == 18, "relleno invisible en los ajustes");

static SettingsData current;

static const SettingsData DEFAULTS = {
  SET_THRESHOLD_DEFAULT,
  SET_HYSTERESIS_DEFAULT,
  SET_BEDTIME_DEFAULT,
  SET_WINDOW_START_DEFAULT,
  SET_WINDOW_END_DEFAULT,
  SET_MAX_ON_DEFAULT,
  LDR_RAW_NIGHT_DEFAULT,
  LDR_RAW_DAY_DEFAULT,
  SET_ABSENT_DEFAULT,
  0,      // sin correccion de temperatura
  0,      // ni de humedad
  0
};

// CRC-16/CCITT. No hace falta nada mejor: solo distingue un bloque escrito por
// nosotros de basura o de una EEPROM virgen.
static uint16_t crc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;

  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
  }
  return crc;
}

static uint16_t clampMinute(uint16_t value, uint16_t fallback) {
  return (value < 1440) ? value : fallback;
}

/*
  Recorta cada campo a un rango con sentido y arregla las combinaciones
  imposibles. La web valida del lado del navegador, pero un pedido HTTP se
  puede armar a mano: un umbral de 300 o una ventana de largo cero dejarian al
  controlador tomando decisiones absurdas para siempre.
*/
static void sanitize(SettingsData &s) {
  if (s.threshold > 100) {
    s.threshold = DEFAULTS.threshold;
  }
  if (s.hysteresis > 100) {
    s.hysteresis = DEFAULTS.hysteresis;
  }

  s.bedtime     = clampMinute(s.bedtime,     DEFAULTS.bedtime);
  s.windowStart = clampMinute(s.windowStart, DEFAULTS.windowStart);
  s.windowEnd   = clampMinute(s.windowEnd,   DEFAULTS.windowEnd);

  // Una ventana de largo cero no dejaria encender nunca.
  if (s.windowStart == s.windowEnd) {
    s.windowStart = DEFAULTS.windowStart;
    s.windowEnd   = DEFAULTS.windowEnd;
  }

  /*
    La hora de dormir tiene que caer dentro de la ventana segura, porque la
    franja de encendido es [inicio de ventana, hora de dormir). Si queda
    afuera, esa franja no tiene sentido: se la lleva al fin de la ventana, que
    es el comportamiento mas conservador (apaga lo antes posible).
  */
  if (!clockMinuteInRange(s.bedtime, s.windowStart, s.windowEnd)) {
    s.bedtime = s.windowEnd;
  }

  if (s.maxOnMinutes > 24 * 60) {
    s.maxOnMinutes = DEFAULTS.maxOnMinutes;
  }

  if (s.rawNight > 1023) {
    s.rawNight = DEFAULTS.rawNight;
  }
  if (s.rawDay > 1023) {
    s.rawDay = DEFAULTS.rawDay;
  }
  // Rango invertido o nulo: el mapeo logaritmico daria valores absurdos.
  if (s.rawDay <= s.rawNight) {
    s.rawNight = DEFAULTS.rawNight;
    s.rawDay   = DEFAULTS.rawDay;
  }

  s.absent = s.absent ? 1 : 0;

  s.tempOffset = constrain(s.tempOffset, -SET_TEMP_OFFSET_MAX, SET_TEMP_OFFSET_MAX);
  s.humOffset  = constrain(s.humOffset,  -SET_HUM_OFFSET_MAX,  SET_HUM_OFFSET_MAX);
  s.spare  = 0;
}

/*
  Intenta tomar el bloque leido como un formato anterior. Devuelve el numero de
  version, con los ajustes en 'out', o 0 si no lo es.
*/
static uint16_t loadOld(const Stored &old, SettingsData &out) {
  size_t len = (old.version == 1) ? SETTINGS_V1_LEN
             : (old.version == 2) ? SETTINGS_V2_LEN : 0;

  if (old.magic != SETTINGS_MAGIC || len == 0
      || old.crc != crc16((const uint8_t *)&old.data, len)) {
    return 0;
  }
  memset(&out, 0, sizeof(out));
  memcpy(&out, &old.data, len);
  return old.version;
}

static void write() {
  Stored stored;

  stored.magic   = SETTINGS_MAGIC;
  stored.version = SETTINGS_VERSION;
  stored.data    = current;
  stored.crc     = crc16((const uint8_t *)&current, sizeof(current));

  EEPROM.put(0, stored);
  EEPROM.commit();
}

void settingsLoad() {
  Stored stored;

  EEPROM.begin(SETTINGS_EEPROM);
  EEPROM.get(0, stored);

  bool valid = stored.magic == SETTINGS_MAGIC
               && stored.version == SETTINGS_VERSION
               && stored.crc == crc16((const uint8_t *)&stored.data,
                                      sizeof(stored.data));

  uint16_t oldVersion = 0;

  if (valid) {
    current = stored.data;
    sanitize(current);
  } else if ((oldVersion = loadOld(stored, current)) != 0) {
    sanitize(current);
    write();
    logPrintf("Ajustes: migrados del formato %u al %u",
              (unsigned)oldVersion, (unsigned)SETTINGS_VERSION);
  } else {
    current = DEFAULTS;
    sanitize(current);
    write();
    logPrintf("Ajustes: EEPROM vacia o invalida, cargo defaults");
    return;
  }

  logPrintf("Ajustes: umbral %u, dormir %02u:%02u, ventana %02u:%02u-%02u:%02u",
            (unsigned)current.threshold,
            (unsigned)(current.bedtime / 60), (unsigned)(current.bedtime % 60),
            (unsigned)(current.windowStart / 60), (unsigned)(current.windowStart % 60),
            (unsigned)(current.windowEnd / 60), (unsigned)(current.windowEnd % 60));
}

const SettingsData &settings() {
  return current;
}

bool settingsSave(const SettingsData &next) {
  SettingsData candidate = next;
  sanitize(candidate);

  if (memcmp(&candidate, &current, sizeof(candidate)) == 0) {
    return false;   // nada cambio: no gastar un ciclo de flash
  }

  current = candidate;
  write();
  logPrintf("Ajustes: guardados");
  return true;
}

void settingsReset() {
  current = DEFAULTS;
  sanitize(current);
  write();
  logPrintf("Ajustes: vueltos a los valores por defecto");
}

bool settingsRouterBssid(uint8_t out[6]) {
  RouterStored stored;
  EEPROM.get(ROUTER_OFFSET, stored);

  if (stored.magic != ROUTER_MAGIC
      || stored.crc != crc16(stored.bssid, sizeof(stored.bssid))) {
    return false;
  }
  memcpy(out, stored.bssid, sizeof(stored.bssid));
  return true;
}

void settingsSaveRouterBssid(const uint8_t bssid[6]) {
  uint8_t known[6];
  if (settingsRouterBssid(known) && memcmp(known, bssid, sizeof(known)) == 0) {
    return;   // el mismo router de siempre: no gastar un ciclo de flash
  }

  RouterStored stored;
  stored.magic = ROUTER_MAGIC;
  memcpy(stored.bssid, bssid, sizeof(stored.bssid));
  stored.crc = crc16(stored.bssid, sizeof(stored.bssid));

  EEPROM.put(ROUTER_OFFSET, stored);
  EEPROM.commit();
}
