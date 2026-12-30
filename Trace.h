/*
  Trace.h - Ultima actividad de la placa, para saber como murio.

  Guarda en la memoria RTC que modulo esta corriendo y, una vez por segundo, la
  hora y el estado de la red. Esa memoria sobrevive a un reinicio (watchdog,
  excepcion, boton RST) y no se gasta como la flash, pero se pierde al cortar la
  energia.
*/

#ifndef TRACE_H
#define TRACE_H

#include <Arduino.h>

enum TraceModule {
  TRACE_SETUP, TRACE_NET, TRACE_OTA, TRACE_WEB, TRACE_BUTTON, TRACE_LIGHT,
  TRACE_CLIMATE, TRACE_TIME, TRACE_CONTROL,
  TRACE_COUNT
};

// Rescata lo que quedo de antes del reinicio. Llamar al principio de setup().
void traceInit();

// Lo pasa al log. Llamar al final de setup(): el arranque llena el log, y las
// primeras lineas son las primeras en borrarse.
void traceReport();

// Anota que modulo empieza a correr.
void traceEnter(TraceModule module);

// Una vez por segundo guarda la hora y el estado de la red.
void traceLoop();

#endif // TRACE_H
