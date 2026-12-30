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

// Pasa al log lo que quedo de antes del reinicio. Llamar despues de logInit().
void traceInit();

// Anota que modulo empieza a correr.
void traceEnter(TraceModule module);

// Una vez por segundo guarda la hora y el estado de la red.
void traceLoop();

#endif // TRACE_H
