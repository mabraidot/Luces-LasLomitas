/*
  TimeSync.h - Sincronizacion de la hora por NTP, con el RTC de respaldo.

  Un DS1302 sano deriva segundos por dia, no un minuto por hora como el de este
  proyecto. Un minuto por hora es un error del 2%, unas 1400 veces lo
  esperable, y apunta a cristal equivocado o modulo clon. Ningun ajuste de
  software lo arregla: habria que corregir la hora todos los dias.

  Como el WiFi ya esta, NTP lo resuelve de raiz. La jerarquia queda asi:

    NTP     sincroniza al conectar y cada 6 h, y escribe al RTC solo si la
            diferencia importa Y si la hora es fresca: una que quedo corriendo
            sola porque se cayo internet no puede pisar al RTC.
    RTC     cubre los cortes de luz y las caidas de WiFi. Es la fuente que lee
            el controlador, SIEMPRE: la logica no necesita saber de donde vino
            la hora ni si hay red.
    Web     el boton "poner en hora" del navegador, respaldo manual.
*/

#ifndef TIMESYNC_H
#define TIMESYNC_H

#include <Arduino.h>

void timeSyncInit();

// No bloquea. Se puede llamar sin conexion sin ningun problema.
void timeSyncLoop();

// Segundos desde la ultima sincronizacion exitosa, o -1 si nunca hubo.
int32_t timeSyncAge();

/*
  Ultima diferencia medida entre NTP y el RTC, en segundos y CON SIGNO:
  positivo = el RTC atrasa. Devuelve false si todavia no hubo ninguna medicion,
  que no es lo mismo que una diferencia de cero.

  No hay sentinela posible: con un RTC en 1970 la diferencia legitima son mil
  millones de segundos, asi que cualquier valor "imposible" que se eligiera
  podria ser real.
*/
bool timeSyncDiff(int32_t &seconds);

/*
  La mejor hora disponible, en la escala de clockEpoch() (local contada como
  UTC): la de NTP si la sincronizacion es fresca, si no la del RTC. Devuelve
  false si no hay ninguna.

  Para FECHAR cosas (el log, los cortes) y no para decidir: el controlador
  sigue leyendo solo el RTC. La diferencia importa porque el RTC de este
  proyecto atrasa del orden de un minuto por hora y NTP lo corrige cada 6 h,
  asi que entre correcciones puede estar varios minutos corrido.
*/
bool timeSyncLocalNow(uint32_t &seconds);

#endif // TIMESYNC_H
