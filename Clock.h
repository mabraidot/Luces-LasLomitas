/*
  Clock.h - La hora local, en la forma en que la usa el resto del proyecto.

  Lee el reloj de sistema de la ESP, que pone en hora TimeSync. Aca no hay
  hardware ni estado: solo conversiones, textos y aritmetica de minutos.

  Sin pila no hay hora al arrancar: clockIsOk() es false hasta la primera
  sincronizacion. Desde ahi queda en true: el cristal de la ESP deriva unos
  pocos segundos por dia, y los eventos tienen resolucion de un minuto.
*/

#ifndef CLOCK_H
#define CLOCK_H

#include <Arduino.h>

// Fecha y hora local
struct ClockDateTime {
  uint8_t  hour;      // 0..23
  uint8_t  minute;    // 0..59
  uint8_t  second;    // 0..59
  uint8_t  day;       // 1..31
  uint8_t  month;     // 1..12
  uint16_t year;      // 2000..2099
  uint8_t  weekday;   // 0 = domingo ... 6 = sabado
};

// Verdadero si el reloj de sistema ya fue puesto en hora.
bool clockIsOk();

// Fecha y hora actuales. Devuelve false si todavia no hay hora.
bool clockGet(ClockDateTime &dt);

/*
  Fecha y hora como texto, "Domingo 31 de diciembre de 2024, 12:34:56", o
  "Sin hora". Apunta a un buffer interno: usarlo antes de la proxima llamada.
*/
const char *clockDateTimeText();

/*
  Segundos desde 1970 en hora LOCAL contada como si fuera UTC. No es un epoch
  "de verdad" (le faltan las tres horas de Argentina), pero al formatearlo con
  los campos UTC de cualquier biblioteca da directamente la hora local.
*/
bool clockEpoch(uint32_t &seconds);

// Minutos desde medianoche de la hora actual, o -1 si no hay hora.
// Es la unidad en la que se configuran la hora limite y la ventana segura.
int16_t clockMinuteOfDay();

/*
  Verdadero si 'minute' cae en el intervalo [start, end), manejando la vuelta
  por medianoche: con start=900 (15:00) y end=240 (04:00), las 23:00 caen
  dentro y las 10:00 no.
*/
bool clockMinuteInRange(uint16_t minute, uint16_t start, uint16_t end);

/*
  Verdadero si 'target' quedo dentro del intervalo (prev, now], tambien con
  vuelta por medianoche. Es la deteccion de flanco de los eventos de reloj:
  evaluando cada 200 ms no se pierde ningun minuto.
*/
bool clockMinuteCrossed(uint16_t prev, uint16_t now, uint16_t target);

#endif // CLOCK_H
