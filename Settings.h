/*
  Settings.h - Configuracion persistente en EEPROM.

  Es la unica fuente de verdad de los ajustes: el resto de los modulos los leen
  de aca, no los guardan por su cuenta. Se editan desde la web, no se
  recompilan.

  El bloque guardado lleva magic + version + CRC. Si la EEPROM esta virgen o
  corrupta se cargan los valores por defecto en lugar de arrancar con basura, y
  el campo de version permite agregar ajustes mas adelante sin perder los que
  ya estaban.
*/

#ifndef SETTINGS_H
#define SETTINGS_H

#include <Arduino.h>

// Los campos nuevos van siempre al final: la migracion de formatos anteriores
// depende de que cada uno sea el comienzo del siguiente (Settings.cpp).
struct SettingsData {
  uint8_t  threshold;     // umbral de luz, 0..100 en la escala logaritmica
  uint8_t  hysteresis;    // puntos que tiene que subir el nivel para rearmar
  uint16_t bedtime;       // hora de dormir, minutos desde medianoche
  uint16_t windowStart;   // inicio de la ventana segura, idem
  uint16_t windowEnd;     // fin de la ventana segura, idem
  uint16_t maxOnMinutes;  // maximo encendido continuo; 0 = desactivado
  uint16_t rawNight;      // calibracion: crudo de noche, lampara apagada
  uint16_t rawDay;        // calibracion: crudo al mediodia, en su posicion
  uint8_t  absent;        // modo ausente: simular presencia (0/1)

  // De aca para abajo, nada influye en las luces (ver handleConfig en WebUi).
  int8_t   tempOffset;    // correccion de temperatura, en decimas de grado
  int8_t   humOffset;     // correccion de humedad, en puntos de %

  /*
    Relleno explicito, siempre en cero. Sin el, el compilador agrega un byte
    invisible para alinear la estructura, y ese byte con basura entraria en el
    CRC y en el memcmp que decide si hay que escribir la flash.
  */
  uint8_t  spare;
};

// Carga desde EEPROM, o los valores por defecto si no hay nada valido.
// Llamar antes que cualquier modulo que use ajustes.
void settingsLoad();

// Ajustes actuales. Solo lectura.
const SettingsData &settings();

/*
  Valida, recorta y guarda. Devuelve true si algo cambio y se escribio.

  Solo escribe la flash cuando hay un cambio real: la EEPROM emulada reescribe
  todo un sector en cada commit(), asi que guardar valores identicos seria
  desgaste puro.
*/
bool settingsSave(const SettingsData &next);

// Vuelve a los valores por defecto y los guarda.
void settingsReset();

/*
  Router conocido: el BSSID (MAC de la radio) del router por el que la placa
  se conecto a la red propia. Net lo usa para reconocer ese mismo router
  cuando vuelve a fabrica y levanta la red abierta STARLINK (ver Net.cpp).

  No es un ajuste: no se edita desde la web ni vuelve con settingsReset(). Va
  en un bloque propio de la EEPROM para no tocar el formato de los ajustes.
*/
bool settingsRouterBssid(uint8_t out[6]);           // false si no hay ninguno
void settingsSaveRouterBssid(const uint8_t bssid[6]); // escribe solo si cambio

#endif // SETTINGS_H
