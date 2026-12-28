/*
  Clock.cpp - Implementacion de la hora local.
*/

#include "Clock.h"
#include "Config.h"

#include <time.h>

// Largo del nombre mas largo ("septiembre" / "miércoles" en UTF-8) mas el terminador
#define NAME_LENGTH     12

// Dias de la semana en memoria de programa (indice 0 = domingo)
static const char day_0[] PROGMEM = "Domingo";
static const char day_1[] PROGMEM = "Lunes";
static const char day_2[] PROGMEM = "Martes";
static const char day_3[] PROGMEM = "Miércoles";
static const char day_4[] PROGMEM = "Jueves";
static const char day_5[] PROGMEM = "Viernes";
static const char day_6[] PROGMEM = "Sábado";

static const char * const dayNames[] PROGMEM = {
  day_0, day_1, day_2, day_3, day_4, day_5, day_6
};
#define DAY_COUNT   7

// Meses en memoria de programa (indice 0 = enero)
static const char month_0[]  PROGMEM = "Enero";
static const char month_1[]  PROGMEM = "Febrero";
static const char month_2[]  PROGMEM = "Marzo";
static const char month_3[]  PROGMEM = "Abril";
static const char month_4[]  PROGMEM = "Mayo";
static const char month_5[]  PROGMEM = "Junio";
static const char month_6[]  PROGMEM = "Julio";
static const char month_7[]  PROGMEM = "Agosto";
static const char month_8[]  PROGMEM = "Septiembre";
static const char month_9[]  PROGMEM = "Octubre";
static const char month_10[] PROGMEM = "Noviembre";
static const char month_11[] PROGMEM = "Diciembre";

static const char * const monthNames[] PROGMEM = {
  month_0, month_1, month_2,  month_3,  month_4,  month_5,
  month_6, month_7, month_8,  month_9,  month_10, month_11
};
#define MONTH_COUNT 12

/*
  Copia a 'target' un nombre desde una tabla en flash.
  Valida el indice: sin esto, un mes 0 genera un indice negativo y se leen
  bytes arbitrarios de la flash (caracteres raros en el monitor serie).
*/
static void nameFromTable(char *target, const char * const *table,
                          int index, int count) {
  if (index < 0 || index >= count) {
    strcpy(target, "???");
    return;
  }
  strncpy_P(target, (const char *)pgm_read_ptr(&table[index]), NAME_LENGTH - 1);
  target[NAME_LENGTH - 1] = '\0';
}

bool clockEpoch(uint32_t &seconds) {
  // time() arranca en 1970: es plausible solo si alguien lo puso en hora.
  time_t utc = time(nullptr);
  if (utc < (time_t)TIME_EPOCH_PLAUSIBLE) {
    return false;
  }
  seconds = (uint32_t)(utc + TZ_OFFSET_SECONDS);
  return true;
}

bool clockIsOk() {
  uint32_t epoch;
  return clockEpoch(epoch);
}

bool clockGet(ClockDateTime &dt) {
  uint32_t epoch;
  if (!clockEpoch(epoch)) {
    return false;
  }

  // gmtime_r sobre el epoch ya corrido devuelve directamente la hora local.
  time_t shifted = (time_t)epoch;
  struct tm tm;
  gmtime_r(&shifted, &tm);

  dt.hour    = (uint8_t)tm.tm_hour;
  dt.minute  = (uint8_t)tm.tm_min;
  dt.second  = (uint8_t)tm.tm_sec;
  dt.day     = (uint8_t)tm.tm_mday;
  dt.month   = (uint8_t)(tm.tm_mon + 1);
  dt.year    = (uint16_t)(tm.tm_year + 1900);
  dt.weekday = (uint8_t)tm.tm_wday;
  return true;
}

const char *clockDateTimeText() {
  ClockDateTime dt;
  if (!clockGet(dt)) {
    return "Sin hora";
  }

  // "miércoles 30 de septiembre de 2025, 23:59:59" entra holgado en 64 bytes
  static char text[64];
  char dayName[NAME_LENGTH];
  char monthName[NAME_LENGTH];

  nameFromTable(dayName, dayNames, dt.weekday, DAY_COUNT);
  nameFromTable(monthName, monthNames, (int)dt.month - 1, MONTH_COUNT);

  // Formato español: dia de la semana, dia, mes, anio y hora en 24 h
  snprintf(text, sizeof(text), "%s %u de %s de %u, %02u:%02u:%02u",
           dayName,
           (unsigned)dt.day,
           monthName,
           (unsigned)dt.year,
           (unsigned)dt.hour,
           (unsigned)dt.minute,
           (unsigned)dt.second);

  return text;
}

int16_t clockMinuteOfDay() {
  uint32_t epoch;
  if (!clockEpoch(epoch)) {
    return -1;
  }
  return (int16_t)(epoch % 86400UL / 60UL);
}

bool clockMinuteInRange(uint16_t minute, uint16_t start, uint16_t end) {
  if (start == end) {
    return false;           // ventana de largo cero
  }
  if (start < end) {
    return minute >= start && minute < end;
  }
  return minute >= start || minute < end;   // cruza la medianoche
}

bool clockMinuteCrossed(uint16_t prev, uint16_t now, uint16_t target) {
  if (prev == now) {
    return false;
  }
  if (prev < now) {
    return target > prev && target <= now;
  }
  return target > prev || target <= now;    // paso por medianoche
}
