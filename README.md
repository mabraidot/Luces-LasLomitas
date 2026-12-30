# Luces exteriores — Las Lomitas

Controlador automático de luces exteriores sobre **ESP8266 NodeMCU v1**.
Enciende al oscurecer, apaga a una hora configurable, y se maneja desde una
tecla de pared o desde una página web que sirve la propia placa en la red local.

Trabaja junto con **Termometro-LasLomitas**: le pide la hora, y le ofrece la
temperatura, la humedad y la presión del exterior. Los cortes de luz y de
internet los vigila el termómetro.

En una línea: **al oscurecer se encienden; a la hora de dormir se apagan; una
acción manual manda hasta el próximo evento.**

---

## Conexionado

### Lado de red, 220 V

Cablear **sin tensión**. Ojo: la tecla de pared y su cable de retorno llevan
220 V.

De la red cuelgan **tres circuitos independientes**, cada uno entre fase y
neutro. Ninguno se mezcla con otro:

```
  1) ALIMENTACION PERMANENTE

     FASE (L) --------> [L]  FUENTE 1  [N] --------> NEUTRO (N)

                             [+V] = 5V
                             [-V] = GND


  2) SENSADO DE LA TECLA

                        +-----------+
     FASE (L) --------> |   TECLA   | --retorno--> [L]  FUENTE 2  [N] --> NEUTRO (N)
                        | de pared  |
                        +-----------+                   [+V] = 5Vb
                                                        [-V] = GNDb

     La FUENTE 2 solo tiene tension cuando la tecla esta CERRADA: es asi como
     la placa sabe en que posicion esta, sin tocar los 220 V.


  3) LAS LUCES

                        +----------------------+
     FASE (L) --------> | [COM]           [NO] | ----> LUCES ----> NEUTRO (N)
                        |         RELE         |
                        | [NC] sin conectar    |
                        +----------------------+

     COM trae la tension; NO la entrega cuando el rele cierra. Va en NO y
     nunca en NC: asi un controlador muerto, un reset o un corte de
     alimentacion dejan las luces APAGADAS.
```

Las tres conexiones a fase (F1, la tecla y COM del relé) y las tres a neutro
(F1, F2 y un polo de las luces) van al **mismo** par de conductores de la
instalación: los tres circuitos comparten los rieles L y N.

### Lado de baja tensión

```
                        +=====================+
      5V (F1, +V) ------| VIN                 |
      GND (F1, -V) -----| GND     NodeMCU v1  |
                        |                     |
                        | 3V3 |----+------------> MCU-680  VCC y CS
                        |          +---[4,7k]---> SDA  (pull-up)
                        |          +---[4,7k]---> SCL  (pull-up)
                        |          +------------> LDR, extremo alto
                        |                     |
                        | GND |-----------------> MCU-680  GND
                        |                     |
                        |  A0 |--- LDR ------> 3V3
                        |     |--- 10k ------> GND
                        |                     |
                        |  D1 |--------------> IN   del modulo de rele
                        |  D2 |--------------> divisor de la tecla
                        |  D4 |  LED interno, no se cablea
                        |  D5 |--------------> SCL  MCU-680
                        |  D6 |--------------> SDA  MCU-680
                        |  D7 |  libre
                        +=====================+
```

**Sensor de temperatura (MCU-680, BME680 con el regulador puenteado):**

```
      3V3 (NodeMCU) ---+--------+--------+---------+-----> VCC
                       |        |        |         +-----> CS   (obligatorio)
                     [4,7k]   [4,7k]   100nF
                       |        |        |
      D5 (GPIO14) -----+--------|--------|---------------> SCL
      D6 (GPIO12) --------------+--------|---------------> SDA
                                         |
      GND ------------------------------+----------------> GND
                                                           SDO  sin conectar
```

El capacitor de 100 nF es opcional y va del lado del sensor.

Si la placa todavía tiene el DS1302, su cable se reutiliza:

| Cable del DS1302 | Pasa a |
|---|---|
| VCC2 (3V3) | VCC, y un puente a CS |
| GND | GND |
| CLK (D5) | SCL |
| DAT (D6) | SDA |
| RST (D7) | se quita |

**Riel del relé, separado del de la placa:**

```
      5V (F1) ---> [IN]  AMS1117-3.3  [OUT] ---> VCC del modulo de rele
      GND -------> [GND]                          (y de ahi a la bobina)

      D1 (GPIO5) --------------------------> IN del modulo
      GND (directo al punto de masa de F1) -> GND del modulo
      Jumper de logica del modulo: INVERSA
```

**Divisor de la tecla, alimentado por la fuente 2:**

```
      5Vb (F2, +V) ---[ 10k ]---+--- D2 (GPIO4)
                                |
                              [ 15k ]
                                |
                               GND (masa comun)
```

10k arriba (al `+V` de F2) y 15k a GND, **en ese orden**: invertidos darían
2,0 V y el pin no leería HIGH nunca. El divisor va del lado del ESP, no del
lado de F2, así el tramo largo de cable lleva 5 V y el nodo de alta impedancia
queda corto.

### Tabla de pines

| Pin | GPIO | Uso | Notas |
|---|---|---|---|
| D1 | 5 | Relé | Lógica inversa: LOW = encendido |
| D2 | 4 | Tecla de pared | `INPUT`, vía divisor desde F2; cerrada = HIGH |
| D4 | 2 | LED de estado | `LED_BUILTIN`, lógica inversa |
| D5 | 14 | I2C SCL — BME680 | Pull-up de 4,7k a 3V3 |
| D6 | 12 | I2C SDA — BME680 `0x77` | Pull-up de 4,7k a 3V3 |
| D7 | 13 | *libre* | Sin restricciones de arranque |
| A0 | ADC | LDR | Divisor con 10k a GND |
| D0 | 16 | *libre* | No usar: ver abajo |
| D8 | 15 | *libre* | No usar: ver abajo |

---

## Lo que no se ve en el diagrama

Las decisiones que costaron encontrar y que el dibujo no muestra.

**El relé va en D1, no en D0.** GPIO16 vive en el dominio RTC y su estado
durante el reset no está garantizado, lo que con lógica inversa significa relé
activado. Y no es un pico: el bootloader corre **200 a 300 ms** antes de que se
ejecute nuestra primera línea, tiempo de sobra para que la bobina levante y las
luces prendan en cada arranque. El escenario grave no es el clic sino el bucle
de arranque: con una fuente al límite, la placa entra en reset repetido y el
relé castañetea, que es exactamente la condición que pega contactos.

**La tecla no va en D8.** GPIO15 debe estar en LOW al encender o la ESP8266 no
arranca. Con una llave de palanca trabada en cerrado durante un corte de luz,
el dispositivo no volvería hasta que alguien fuera a mover la tecla.

**El relé arranca apagado por hardware.** El pull-up interno del módulo mantiene
`IN` en alto durante todo el bootloader. En código, `digitalWrite(HIGH)` va
**antes** de `pinMode(OUTPUT)`, para que el pin salga a nivel seguro sin un
glitch por bajo.

**Las dos masas DC tienen que estar unidas.** Las fuentes chicas de 220 V son
aisladas, así que sus salidas flotan una respecto de la otra; sin unir los
negativos, el divisor de la tecla no tiene referencia y la lectura de D2 no
significa nada. Es el error más fácil de cometer y el más difícil de
diagnosticar, porque a veces "casi" funciona por acoplamiento capacitivo.

**El AMS1117 alimenta solo la bobina.** El BME680 y el divisor del LDR van al 3V3
del NodeMCU. El ADC del ESP8266 no mide de forma ratiométrica, así que si el LDR
colgara del riel del relé, cada conmutación metería un escalón en la lectura de
luz — un error *correlacionado con el estado del relé*, justo lo que la lógica
de control evita por diseño.

**El relé de 3 V consume más que el de 5 V, no menos.** La potencia de bobina de
la familia JQC3F es constante en ~0,36 W, así que al bajar la tensión sube la
corriente: 132 mA a 3,3 V contra 71 mA a 5 V. Por eso hace falta el AMS1117
dedicado, y por eso la bobina no puede colgar del regulador del NodeMCU, que
alimenta al ESP8266 y sus picos de 300 mA.

**Los pines GND del NodeMCU son un solo nodo**, pero estar en la misma red no es
lo mismo que ser equivalente: la corriente de la bobina atraviesa el plano de la
placa. Los números dicen que no importa — 5 a 20 mΩ dan 0,7 a 2,6 mV con
132 mA, contra 3,22 mV que vale una cuenta del ADC. Lo ideal teórico sería masa
en estrella al borne `[-V]` de F1, pero no justifica rehacer el cableado.

**El I2C va en D5/D6, no en D1/D2 como en el termómetro.** Los dos aparatos
usan el mismo sensor pero el cableado **no se copia**: acá D1 es el relé y D2 la
tecla. Con SCL en D1, cada medición conmutaría las luces.

**Los pull-ups hay que ponerlos.** En el termómetro el bus lo comparte el módulo
del DS3231, que trae los suyos. Acá el sensor está solo, y los internos de la
ESP8266 (decenas de kΩ) son débiles para un tramo de cable. Si el módulo trae
resistencias propias quedan en paralelo y no molestan.

**El sensor va a 3V3 del NodeMCU, nunca a 5 V ni al AMS1117.** Con el regulador
puenteado, VCC llega directo al chip, que soporta 3,6 V como máximo; conviene
marcar el módulo ("SOLO 3V3"). Y el riel del AMS1117 lleva el ruido de la bobina.

**CS a 3V3, siempre.** El BME680 elige entre I2C y SPI según CS al encender. Al
aire puede arrancar en SPI y no responder hasta cortarle la alimentación.

**Si el sensor no aparece**, el log dice cómo están las líneas:

| Log | Qué revisar |
|---|---|
| `lineas libres, nadie contesta` | Alimentación, CS, SDA y SCL cruzados, un cable cortado |
| `SDA (D6) fija en 0`, `SCL (D5) fija en 0` | Un corto a GND, o el módulo sin alimentar |
| `SDA estaba trabada, la destrabe` | Nada: la placa se reinició en medio de una lectura y se recuperó sola |

Lo busca cada 10 s, así que no hace falta reiniciar.

**Dónde va el sensor.** Fuera de la caja, a la sombra y ventilado, protegido de
la lluvia y lejos de la lámpara: el sol, la ESP8266 y la lámpara lo calientan.
Cable de 10 a 30 cm, separado del de 220 V.

---

## La lógica de control

Es la parte central. El enfoque ingenuo es evaluar una condición continua:

```cpp
if (luz < umbral) encender(); else apagar();     // NO
```

Eso falla de dos maneras. **El modo manual se vuelve imposible**: apagás la luz
y la condición la vuelve a encender en el ciclo siguiente. Y **el sensor se
realimenta** con la propia lámpara: ilumina el LDR, la lectura sube, apaga, la
lectura baja, enciende. Oscila para siempre.

La solución es tratar las reglas automáticas como **transiciones**, no como
estados. El relé es una variable que solo cambia cuando ocurre un evento.

| Evento | Cuándo dispara | Acción |
|---|---|---|
| **Atardecer** | nivel bajo el umbral, sostenido 30 s, dentro de la franja de encendido, con el disparador armado | Encender |
| **Aclaró** | nivel sobre `umbral + histéresis`, sostenido 2 min, y estaba oscuro cuando se encendió | Apagar y rearmar |
| **Hora de dormir** | el reloj cruza la hora límite | Apagar |
| **Cierre de ventana** | el reloj cruza el fin de la ventana segura | Apagar, incondicional |
| **Manual** | toque en la web, o cualquier flanco de la tecla | Invertir |
| **Watchdog** | el relé lleva N horas encendido | Apagar |

### La franja de encendido no es la ventana segura

La **franja de encendido** es `[inicio de ventana, hora de dormir)` — 15:00 a
23:00 con los valores por defecto. Es el único tramo en que el atardecer puede
disparar. Entre la hora de dormir y el cierre de la ventana (23:00 a 04:00) no
puede: ya pasó la hora de dormir.

Del rango seguro, cada extremo hace algo distinto. **El inicio abre la franja**,
así que una tormenta al mediodía no enciende las luces. **El fin apaga
incondicionalmente**, y es puro seguro para los encendidos manuales que ningún
otro evento alcanzaría a apagar.

### El armado del disparador

Una sola variable, `duskArmed`, hace funcionar el resto:

- Se **desarma** cuando el atardecer dispara.
- Se **rearma** cuando el nivel sube sobre `umbral + histéresis` **y el relé
  está apagado**.

Esa condición `!relayIsOn()` no es un detalle. Bajo la galería la lámpara le
pega al sensor, así que con la luz encendida el nivel sube sobre
`umbral + histéresis` y el disparador se rearmaría. Entonces la hora de dormir
apagaría y, medio minuto después, el atardecer volvería a encender: luces
prendidas toda la noche, u oscilando. Como la lámpara solo puede alterar la
lectura cuando está encendida, ignorar el rearme mientras está prendida quita
por completo su influencia.

**Arranca en `true`**, y eso no es obvio: si arrancara desarmado, un corte de
luz a las 21:00 dejaría las luces apagadas toda la noche, porque el nivel ya
está bajo y el disparador solo se arma cuando la luz *sube*.

### "Aclaró": el evento peligroso

Existe por un caso concreto: una tormenta oscurece el cielo a las cuatro de la
tarde, las luces encienden bien, y si se disipa antes del atardecer quedarían
prendidas en pleno día hasta las 23:00.

Pero es el único evento que apaga por exceso de luz, o sea el que puede
realimentar. Tres cosas lo acotan:

**Solo actúa si estaba oscuro al encender.** El criterio no es *quién* encendió
sino *si había luz* en ese momento. Quien prende la luz con el cielo claro ya
sabía que estaba claro; que aclare no le aporta nada. Quien la prende a oscuras
la prendió **porque** no había luz, así que apagar cuando vuelve es coherente —
sea el atardecer o una persona a las cinco de la mañana.

**Se comprueba, no se predice.** El aparato controla la lámpara, así que hace un
experimento sobre sí mismo: cuando "aclaró" apaga, mira qué le pasa al nivel
tres segundos después.

| Al apagar | Qué significa |
|---|---|
| el nivel se queda alto | era luz de día; la decisión estuvo bien |
| el nivel **cae** bajo `umbral + histéresis` | lo tenía alto la propia lámpara: **queda probado** que la histéresis no alcanza |

En el segundo caso el evento se desactiva hasta que cambien los ajustes, y la
web lo informa. Esto no se puede engañar, porque no depende de interpretar una
medición ambigua: es una prueba controlada con una sola variable — la lámpara —
que el aparato mismo maneja. Cuesta un único ciclo de aprendizaje.

Una versión anterior intentaba **predecirlo**, midiendo cuánto sube el nivel al
encender. Esa medición es una heurística frágil: no distingue "la lámpara sumó
luz" de "cambió la luz ambiente", así que tapar y destapar el sensor con la mano
la contamina. Sigue existiendo, pero **solo como dato informativo** — sirve para
saber si conviene ponerle una visera al sensor.

**Confirmación de 2 minutos**, cuatro veces la del atardecer. Pero la protección
principal contra el ciclado no es ese tiempo sino la **histéresis**: para volver
a encender, el nivel tiene que caer desde `umbral + histéresis` hasta el
`umbral`, unos 10 puntos en escala logarítmica, o sea **un factor de 1,5 en el
crudo**. No alcanza un parpadeo.

### Arranque en frío

Al energizar, el controlador no sabe nada del pasado y tiene que deducir cómo
arrancar. No hace falta ninguna lógica especial: alcanza con relé apagado,
`duskArmed = true`, y no evaluar nada hasta que el sensor esté asentado y
haya hora (ver [Sin hora](#sin-hora)).

| Hora del arranque | Nivel | Resultado al llegar la hora |
|---|---|---|
| 21:00 (en la franja) | bajo | **enciende** — recuperación tras un corte |
| 17:00 | alto | apagado, enciende al atardecer |
| 16:00 | bajo (tormenta) | **enciende** |
| 02:00 (pasó la hora límite) | bajo | apagado ✓ |
| 10:00 (antes de la franja) | alto | apagado, enciende al atardecer |

La fila de las 02:00 es la que justifica la definición de la franja: sin ella,
arrancar armado a las 2 de la mañana con el nivel bajo encendería las luces con
la hora de dormir ya pasada.

La confirmación del atardecer es de **3 s** durante los primeros 20 s de vida en
lugar de 30 s: en el arranque no seguimos una transición sino que leemos un
estado estable.

### Cuando cambia la referencia, no la hora

Los eventos de reloj se detectan por **flanco**, y eso deja un hueco: si lo que
cambia no es la hora sino la *referencia*, el cruce no ocurre nunca.

- Se mueve la hora de dormir a una **ya pasada**: el reloj no vuelve a cruzarla.
- **Una puesta en hora** salta por encima de la hora de dormir.

En los dos casos las luces se quedarían encendidas hasta el cierre de la
ventana. Se ve como "el modo manual no se suelta nunca", pero no hay ningún modo
manual: es el evento que nunca llega a existir.

La solución es reaplicar la regla en forma de **estado** cuando cambia la
referencia, acotada de dos maneras: **solo puede apagar, nunca encender**, y
**solo corre cuando cambian los ajustes o salta el reloj**. El tramo que se
comprueba es `[hora de dormir, fin de ventana)`, así que un encendido manual de
las 10 de la mañana sobrevive a que se edite cualquier ajuste.

### Sin hora

La placa no tiene reloj con pila: después de un corte de luz arranca sin hora, y
la recibe cuando vuelve el WiFi (ver [La hora](#la-hora)).

**Los primeros 10 minutos la espera sin encender por el atardecer.** Si no, un
corte a las 3 de la mañana prendería las luces: también está oscuro. En cuanto
llega la hora decide, y si corresponde enciende en el momento. La tecla funciona
siempre.

**Pasados 10 minutos sin hora trabaja en modo degradado**: el atardecer dispara
ignorando la franja, "aclaró" sigue funcionando —no necesita reloj—, y el
apagado queda a cargo del watchdog con `maxOnMinutes` reducido a **6 h**. Cuando
la hora llega, apaga si ya pasó la hora de dormir.

Una vez en hora, perder el WiFi no importa: la ESP sigue contando sola y deriva
unos segundos por día.

### Modo ausente: simular presencia

Para cuando la casa queda vacía. Se activa en Ajustes y se guarda en la EEPROM,
así que sobrevive a los cortes de luz. Hace dos cosas:

- **La hora de dormir se corre hasta ±20 min al azar**, un sorteo por día al
  abrir la ventana segura. Apagar todas las noches a las 23:00 en punto también
  es un patrón. La hora sorteada rige para todas las reglas que miran la hora de
  dormir —el apagado, la franja del atardecer y la reaplicación por estado—, o
  se contradirían entre ellas.
- **Al cruzar la hora de dormir se sortea el plan de la noche:** 2 o 3
  encendidos de 5 a 20 min, separados al menos 20 min, entre la hora de dormir y
  el fin de la ventana. El sobrante de la noche se reparte al azar entre los
  huecos, así que el plan cambia cada noche y no se amontona al principio. Los
  números salen del generador por hardware de la ESP.

Reglas que lo acotan:

- **Los encendidos simulados no habilitan "aclaró".** Son a oscuras, pero nadie
  los prendió *porque* estuviera oscuro. Si lo habilitaran, con una lámpara que
  le sube el sensor, "aclaró" apagaría a los dos minutos, la comprobación
  concluiría que realimenta y lo dejaría desactivado el resto del viaje.
- **El apagado del plan sólo apaga lo que prendió el plan**, y tiene además un
  tope de 25 min por `millis()`: si la hora salta en medio de un
  encendido, el cruce que lo apaga podría no ocurrir nunca.
- **Un evento manual cancela la simulación hasta el día siguiente.** Si alguien
  toca la llave o el foco, hay alguien en la casa.
- **Corte de luz a mitad de la noche:** al recibir la hora dentro del tramo se sortea
  un plan para lo que queda.

El plan de la noche se ve en Diagnóstico. Para probarlo sin esperar: poner la
hora de dormir a 2 minutos y el fin de ventana a hora y media, y activar el
modo ausente —activarlo dentro de la noche arma el plan en el momento—.

---

## El sensor de luz

LDR entre 3V3 y A0, con 10k entre A0 y GND. La lectura sube con la luz.

**Rango medido:** ~1023 a cielo abierto (saturado), ~200 en interior con día
nublado, ~10 a 20 de noche. Dos décadas.

Que sature en 1023 no es un problema: en el extremo brillante solo hace falta
saber "hay luz de día", no cuánta. Toda la información que importa vive en el
extremo oscuro, y bajar la resistencia para evitar el recorte **empeoraría** ese
extremo.

Tres capas de procesamiento:

**Sobremuestreo.** 16 lecturas de `analogRead()` cada 50 ms, acumuladas sin
dividir. Conserva 4 bits extra y promedia el ruido del ADC (±2 a ±5 cuentas,
peor con el WiFi transmitiendo).

**Media móvil exponencial** en `float`, con constante de tiempo de ~800 ms. En
`float` a propósito: la ESP8266 no tiene FPU, pero a 20 muestras por segundo el
costo es irrelevante y evita el error de truncamiento de la EMA entera, donde la
media nunca llega al valor final. **Se siembra con la primera lectura real**, no
en 0 — si arrancara en 0, el nivel reportado durante el primer segundo sería
"oscuridad total" mientras la media trepa, y el arranque en frío vería un falso
"está oscuro" justo cuando decide si encender.

**Mapeo logarítmico a 0–100.** Con dos décadas de rango, un mapeo lineal metería
todo el crepúsculo en los primeros 10 puntos. El logaritmo puro da una escala
perceptualmente uniforme, donde cada duplicación del crudo suma una cantidad
fija de puntos:

```cpp
nivel = 100 × (ln(raw) − ln(rawNoche)) / (ln(rawDia) − ln(rawNoche))
```

| crudo | lineal | **logarítmico** | qué es |
|---|---|---|---|
| 15 | 0 | **0** | noche cerrada |
| 30 | 1 | **16** | |
| 60 | 4 | **33** | crepúsculo |
| 200 | 18 | **61** | interior, día nublado |
| 1023 | 100 | **100** | exterior a pleno |

Efecto lateral útil: en escala logarítmica, una cantidad fija de puntos es un
**factor fijo** en el crudo, que es el comportamiento correcto para un sensor de
luz.

### Calibración

`rawNoche` y `rawDia` son configuración en EEPROM, ajustables desde la web con
un botón "actual". Dos trampas:

- **`rawDia` se mide bajo la galería**, no a cielo abierto. Bajo el techo la
  lectura es bastante menor, y calibrar con 1023 comprime todo el rango real en
  la mitad baja de la escala.
- **`rawNoche` se mide con la lámpara apagada.** Con las luces encendidas se
  está midiendo la propia lámpara.

---

## Arquitectura

Funciones libres con prefijo, estado `static` privado en cada `.cpp`, sin clases
ni objetos globales expuestos. El `.ino` no tiene lógica: solo llama a los
`*Init()` y los `*Loop()`.

| Archivo | Responsabilidad |
|---|---|
| `Config.h` | Pines y constantes, en un solo lugar |
| `Secrets.h` | Credenciales. **No se versiona** |
| `Log.*` | Buffer circular en RAM, espejado a Serial |
| `Trace.*` | Última actividad en memoria RTC, para explicar un reinicio |
| `Relay.*` | D1 con la lógica inversa encapsulada |
| `Button.*` | D2, antirrebote, flancos en modo latching |
| `Settings.*` | EEPROM con magic + versión + CRC |
| `LightSensor.*` | A0: sobremuestreo, EMA, mapeo logarítmico |
| `Clock.*` | La hora local: conversiones, textos y cruces de minuto |
| `Climate.*` | El BME680, con el driver del termómetro |
| `LightController.*` | **El cerebro.** La máquina de eventos |
| `Net.*` | WiFi con backoff, mDNS, NetBIOS, LED de estado |
| `Gateway.*` | Ping al router: detecta el WiFi conectado pero muerto |
| `TimeSync.*` | Pide la hora al termómetro; NTP de respaldo |
| `Ota.*` | Actualización de firmware por WiFi |
| `WebUi.*` + `Page.h` + `Icon.h` | Servidor, página y icono |

**`LightController` es el único dueño del relé.** Ni la web ni la tecla lo tocan
directo. Y no conoce `Net` ni `WebUi`, por lo que una falla de red no puede
afectar a las luces.

Dos llamadas cruzan entre módulos y merecen nombre propio:

- **`lightControllerManualToggle()`** — la invocan `WebUi` y el sketch.
- **`lightControllerClockChanged()`** — la invocan `TimeSync` y `WebUi` después
  de poner el reloj en hora. Resincroniza el rastreador de flancos, sin lo cual
  corregir la hora a las 22:50 dispararía "hora de dormir" al instante.

**Sin un solo `delay()` en `loop()`.** Cada módulo se autolimita con `millis()`.

| Tarea | Cada |
|---|---|
| `server.handleClient()`, OTA | cada vuelta |
| tecla | cada vuelta (un `digitalRead` cuesta µs) |
| sensor | 50 ms |
| máquina de eventos | 200 ms |
| medición de temperatura | 1 min (5 s tras una falla) |
| pedido de hora | 1 h |

---

## Red

**La red es opcional.** El aparato tiene que encender y apagar las luces igual de
bien sin WiFi, sin internet y sin router. Nada bloquea el arranque, y **nunca se
reinicia la placa por problemas de red**: un reinicio hace clic en el relé y
pierde el estado.

**Backoff escalonado:** 15 s, 30 s, 60 s, y de ahí cada 60 s indefinidamente.
Reinicio de la radio cada 10 fallos, porque la pila WiFi de la ESP8266 se traba
en algunos estados y no sale sola.

**WiFi conectado pero muerto.** La radio puede creer que sigue conectada sin que
pase un solo paquete: el 30/12/2026 la placa estuvo así casi seis horas, con la
llave y las luces andando y figurando en la app de Starlink. Por eso se le hace
un **ping al router** cada minuto. Si falla, se repite cada 10 s, y a las 6
fallas seguidas se reinicia **solo la radio**: el relé no se entera. Si no sirve,
la espera se duplica en cada intento, hasta unos 20 minutos, para no cortar a
cada rato una red que quizá anda. No actúa si el router no contestó ningún ping
desde el arranque. El diagnóstico muestra hace cuánto contestó y cuántas veces
se reinició la radio.

### Respaldo: la red de fábrica del router

Si el router de Starlink vuelve a la configuración de fábrica (pasó una vez, con
la tensión fluctuando), la red propia desaparece y en su lugar queda una red
**abierta** llamada `STARLINK`. Sin respaldo, la placa se quedaría sin NTP, que en
esa red es la única fuente de hora: el termómetro no la sirve ahí.

Cada vez que falla un intento con la red propia, antes de esperar se prueba
`STARLINK`, pero **solo la del router propio**: la conexión se fija a su BSSID
(la MAC de la radio), que no cambia al volver a fábrica. Otra red con el mismo
nombre se ignora. El BSSID se aprende solo en la primera conexión a la red
propia y queda en la EEPROM (bloque aparte de los ajustes, se escribe solo si
cambia el router); el log muestra `router registrado para el respaldo`.

En la red de fábrica la placa **solo sale hacia internet**: se apagan la web, la
OTA, mDNS y NetBIOS, porque la red no tiene cifrado y cualquiera en el alcance
podría usar la web, que no tiene contraseña. El LED parpadea rápido.

No hace falta volver "en segundo plano": el router levanta una red o la otra.
Al reconfigurarlo, `STARLINK` desaparece y el ciclo vuelve a empezar por la
red propia.

Tres detalles de la ESP8266 que hay que resolver a mano:

**`WiFi.persistent(false)`** es obligatorio. Por defecto el SDK escribe las
credenciales en flash en **cada** `WiFi.begin()`. Con reintentos cada 60 s son
~1400 escrituras por día sobre el mismo sector: desgaste real que termina en
corrupción a los meses, y no se parece a un problema de red cuando aparece.

**`WiFi.setSleepMode(WIFI_NONE_SLEEP)`.** El modem sleep apaga el receptor entre
beacons, y eso descarta paquetes **multicast** — que es lo que usa mDNS. Es la
razón por la que `luces.local` resolvía a veces y a veces no. También se
pierden SYN entrantes, así que el primer pedido tras un rato de inactividad
falla. Cuesta ~15 mA, irrelevante enchufado a la red.

**`server.keepAlive(true)`.** El core lo trae desactivado, así que cada consulta
de `/s` abría y cerraba su propia conexión TCP: ~1800 por hora, cada una
dejando un socket en `TIME_WAIT`. La lwip de la ESP8266 tiene pocos PCB, se
agotan, y las conexiones nuevas se rechazan.

**`WEB_SEND_MS`.** La web atiende de a un pedido, y mandar una respuesta bloquea
el loop. Un cliente que deja de recibir (un celular que se bloquea a mitad de una
descarga) frenaba a los demás, a la llave y a las reglas unos 5 s: ahora cada
escritura espera como mucho 2 s sin avance. En la página, cada consulta se
abandona a los 8 s y se reintenta.

### Cómo llegar a la placa

| Desde | Usar |
|---|---|
| Windows | `http://luces/` — NetBIOS, que es lo que Windows entiende de fábrica |
| iPhone, iPad, macOS, Android 12+ | `http://luces.local/` — mDNS |
| Cualquier cosa | la IP, que siempre funciona |

Windows no resuelve `.local` sin Bonjour instalado: Chrome devuelve
`DNS_PROBE_POSSIBLE` porque el resolver del sistema no contesta. Por eso el
proyecto responde a los dos protocolos.

El cartel del arranque imprime las tres opciones por Serial, en **cada**
reconexión y no solo la primera, porque con DHCP la IP puede cambiar. Y el LED
integrado parpadea buscando red y queda fijo al conectar, que resuelve el "¿se
conectó o no?" parado abajo de la galería sin necesidad de Serial.

### Actualización por WiFi

La placa aparece en **Herramientas → Puerto → Puertos de red** del IDE como
`luces`, y se sube igual que por USB.

El anuncio por mDNS lo hace `Net`, no `Ota`: `ArduinoOTA.begin()` arranca su
propio responder por defecto, y dos responders en la misma placa se pelean el
puerto multicast. Así `Ota` llama a `begin(false)` y `Net` publica el servicio
junto al de HTTP, rehaciendo los dos en cada reconexión.

Dos efectos que conviene conocer. **Durante la subida `loop()` se detiene** — el
relé mantiene su estado, porque es un contacto mecánico, pero no se evalúa
ningún evento. Y **al terminar la placa se reinicia**, lo que pasa por
`relayInit()`: actualizar de noche apaga las luces y las vuelve a encender unos
cinco segundos después. Conviene actualizar de día.

Después de un OTA, el diagnóstico muestra `Software/System restart` como motivo
del último reinicio. Conviene saberlo para no confundirlo con un brownout de la
bobina, que es lo que ese campo está ahí para detectar.

---

## La web

`ESP8266WebServer` del core, síncrono. Cero dependencias extra, y para un
cliente que consulta cada 2 s va sobrado.

| Ruta | Qué hace |
|---|---|
| `GET /` | La página, desde PROGMEM |
| `GET /s` | Estado, ~250 bytes de JSON |
| `GET /clima` | Todo lo del sensor de temperatura, para el termómetro |
| `GET /l` | Últimas líneas del log |
| `GET /i.png`, `/m.webmanifest` | Icono y manifiesto de app |
| `POST /t` | Alternar |
| `POST /c?...` | Guardar configuración |

Todo se arma con `snprintf` sobre buffers `static`. **Nunca con `String`**: la
fragmentación del heap es la causa número uno de reinicios misteriosos en
proyectos ESP8266 con servidor web.

**La página no se cachea, a propósito.** El uso es esporádico —pueden pasar
semanas sin que nadie la abra mientras las luces funcionan solas—, así que
cualquier `max-age` vence antes del próximo uso y no ahorra nada. Lo único que
lograría es mostrar una versión vieja después de reprogramar. El icono y el
manifiesto sí se cachean: se piden en cada carga y pesan tres veces más.

Detalles de la página: foco SVG con glow por `filter: drop-shadow()`,
actualización **optimista** al tocarlo, sondeo con `setTimeout` encadenado y no
`setInterval` —con `setInterval`, si un pedido tarda, los siguientes se apilan y
saturan la ESP—, y pausa del sondeo con la pestaña oculta.

El bloque de **diagnóstico** existe porque en la instalación no hay monitor
serie: motivo del último reinicio, uptime, memoria libre, RSSI, aporte de la
lámpara, de dónde salió la hora, el estado del sensor y el log en RAM.

**Si la placa se reinicia sola**, la última actividad (hora, módulo que corría,
estado de la red) queda en la memoria RTC y aparece al principio del log nuevo
como `Antes del reinicio`. Esa memoria sobrevive al watchdog y a una excepción,
pero **no a un corte de energía**, y en la instalación el botón RST no está al
alcance. Por eso, si la web no contesta, antes de cortar: esperar unos 5 minutos
a que se recupere sola, y probar la llave (si anda, la placa no está colgada).

### Datos del exterior: `GET /clima`

```json
{"r":1,"t":184,"h":612,"dp":108,"p":10132,"age":12,"sen":"ok","sf":0}
```

| Campo | Qué es |
|---|---|
| `r` | 1 si hay una lectura de menos de 3 min |
| `t`, `dp` | temperatura y punto de rocío, en décimas de °C |
| `h` | humedad relativa, en décimas de % |
| `p` | presión a la altura del lugar, en décimas de hPa |
| `age` | segundos desde la última lectura buena |
| `sen` | `ok`, `midiendo`, `fallando` o `buscando sensor` |
| `sf` | mediciones fallidas desde el arranque |

Sin lectura reciente, los cuatro valores van en `null`. Son los mismos nombres y
unidades que usa el termómetro en su `/s`, y también salen ya corregidos (ver
[Ajustes](#ajustes)).

El termómetro puede llegar por `http://luces.local/clima` o, sin depender de
mDNS, a la IP desde la que esta placa le pide la hora. En la red de fábrica del
router el endpoint no atiende.

---

## La hora

La placa no tiene reloj propio. La hora la da **Termometro-LasLomitas**, que tiene
un DS3231 con pila, por UDP (el protocolo está en su README, *Servicio de hora*).

| Fuente | Cuándo |
|---|---|
| **Termómetro** | al conectar y después cada hora. La primera vez por broadcast; después directo a la IP que contestó, y si deja de contestar vuelve al broadcast |
| **NTP directo** | respaldo: si el termómetro no contesta en 1 min (o falta al pedido de cada hora), y en la red de fábrica del router. Se apaga cuando el termómetro vuelve |

Se trabaja en **UTC** y las −3 h se aplican aritméticamente al leer. Argentina es
UTC−3 fijo, sin horario de verano.

Un cambio de **60 s** o más, y la primera puesta en hora, resincronizan los
eventos del controlador. Menos que eso no: los eventos tienen resolución de un
minuto.

---

## Ajustes

En EEPROM, con magic + versión + CRC. Si está virgen o corrupta, carga los
valores por defecto en lugar de arrancar con basura. **Solo escribe cuando algo
cambió de verdad** (`memcmp` antes del `commit`): la EEPROM emulada reescribe
todo un sector en cada commit.

| Ajuste | Default |
|---|---|
| Umbral de luz | 30 |
| Histéresis de rearme | 10 |
| Hora de dormir | 23:00 |
| Ventana segura | 15:00 – 04:00 |
| Máximo encendido | 12 h |
| Modo ausente | apagado |
| `rawNoche` / `rawDia` | 15 / 1023 *(provisorio)* |
| Corrección de temperatura | 0 (±5,0 °C) |
| Corrección de humedad | 0 (±20 %) |

**Corrección del sensor de temperatura.** Sirve para igualarlo con un termómetro
de confianza, puestos uno al lado del otro un buen rato. La humedad no se corrige
sumando un número: el mismo aire medido 1 °C más caliente da unos 6 puntos menos,
así que se recalcula a la temperatura corregida. La corrección de humedad es solo
para lo que quede de diferencia. Cambiarla no afecta a las luces.

Al cambiar el formato (la versión 2 agregó el modo ausente; la 3, la corrección
del sensor) se **migra** el bloque anterior en lugar de cargar los valores por defecto: si no, se perdería
la calibración del LDR, que es lo único que no se reconstruye sin esperar al
mediodía.

Todo campo se recorta al cargar y al guardar. La web valida del lado del
navegador, pero un POST se puede armar a mano: un umbral de 300 o una ventana de
largo cero dejarían al controlador tomando decisiones absurdas para siempre.

---

## Compilar y subir

Requiere el core **ESP8266 3.1.2**, sin librerías externas.

1. Copiar `Secrets.h.template` a `Secrets.h` y completar SSID y contraseña.
2. Placa: **NodeMCU 1.0 (ESP-12E Module)**.
3. **CPU Frequency: 160 MHz.** Duplica el rendimiento del parsing HTTP y es
   gratis.
4. **Flash Size: 4MB (FS:none, OTA:~1019KB).** El proyecto no usa LittleFS — la
   página y el icono viven en PROGMEM —, así que reservar filesystem sólo recorta
   el espacio libre que la OTA necesita para escribir la imagen nueva mientras
   corre la vieja. El binario anda por los 400 KB: con `FS:none` el tope de OTA
   es ~1019 KB, con `FS:3MB` sería ~512 KB. Los ajustes guardados no dependen de
   esto: el sector de EEPROM está en `0x405fb000` en los tres layouts.
5. Subir por USB la primera vez; después por red. Por USB, **Erase Flash: Only
   Sketch**. Con *All Flash Contents* se borra la EEPROM, y con ella el umbral,
   las ventanas y la calibración del LDR.

```
arduino-cli compile --fqbn esp8266:esp8266:nodemcuv2:xtal=160,eesz=4M .
```

Para regenerar el icono después de cambiar el dibujo o los colores:

```
python tools-icon.py     # reescribe Icon.h
```

---

## Pendiente

- **Termómetro:** consultar `GET /clima`. Todavía no lo hace.
- **Calibrar el sensor de temperatura** ya montado, contra un termómetro de
  confianza.
- **Calibrar el LDR** en su posición definitiva: `rawDia` al mediodía con cielo
  despejado, `rawNoche` de noche con la lámpara apagada, y el crudo en el
  crepúsculo para elegir el umbral.
- **Mirar "Aporte de la lámpara"** la primera vez que encienda de noche ya
  montado. Ese número dice si conviene ponerle una visera al sensor.
- **IP fija con caída a DHCP**, cuando estén la subred y el gateway del
  Starlink. El router de Starlink no tiene reservas de DHCP, así que la IP fija
  va en la ESP; conviene una dirección alta (`.240` y por ahí). El respaldo a
  DHCP es lo que evita que una IP mal configurada deje el dispositivo
  inalcanzable.
- **Pulsador en lugar de la tecla de palanca.** Con una llave de palanca la
  posición no indica el estado de la luz, porque el reloj, el sensor y la web
  también lo cambian. Un pulsador momentáneo no tiene posición que pueda
  mentir.
- **Contraseña de OTA**, si se quiere: sin ella, cualquiera en la red local
  puede reprogramar una placa que maneja 220 V.
