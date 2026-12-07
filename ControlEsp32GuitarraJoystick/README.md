# Versión joystick (para teléfono)

Variante del firmware para jugar Clone Hero en **Android**. La guitarra se anuncia por Bluetooth como un control
con cruceta en vez de una lista de botones numerados, y un mismo sketch sirve para tres guitarras con cableado
distinto.

## Por qué existe

La versión original envía los 10 pulsadores como botones HID 1 a 10. Android convierte cada número en una tecla
fija, y varias de ellas no las leen la mayoría de los juegos:

| Botón HID | Tecla en Android | ¿Lo leen los juegos? |
|---|---|---|
| 3 | `BUTTON_C` | A menudo no |
| 6 | `BUTTON_Z` | A menudo no |
| 9 | `BUTTON_L2` | A veces solo como gatillo analógico |

Esta versión usa la cruceta para el rasgueo, como las guitarras de Xbox 360, y botones que el juego sí reconoce.

## Qué recibe el teléfono

| Pulsador | Llega al teléfono como |
|---|---|
| Traste verde | `A` |
| Traste rojo | `B` |
| Traste amarillo | `Y` |
| Traste azul | `X` |
| Traste naranja | `L1` |
| Rasgueo arriba | Cruceta arriba |
| Rasgueo abajo | Cruceta abajo |
| Start | `START` |
| Select | `R1` |
| Extra (p. ej. Star Power) | Cruceta izquierda en la morada; `R2` en la verde y la naranja |

Select no se envía como `SELECT` porque en las pruebas con el teléfono no funcionó:

| Botón enviado por Select | Resultado en el teléfono |
|---|---|
| `SELECT` (HID 11) | El juego no lo reconoce |
| `THUMBL` (HID 14) | No llega al teléfono |
| `R2` (HID 10) | Llega al teléfono, pero el juego no lo reconoce |
| `R1` (HID 8) | Funciona |

Por la misma razón, en la guitarra morada el botón Extra va por la cruceta izquierda en vez de `R2`. Si se
sostiene Extra mientras se rasguea, la cruceta sale en diagonal.

## Guitarras

Al inicio del sketch deje sin comentar una sola línea `#define GUITARRA_...`. Cada guitarra tiene su nombre
Bluetooth, sus pines y su polaridad:

| | Verde | Morada | Naranja |
|---|---|---|---|
| Nombre Bluetooth | Guitarra Verde | Guitarra Morada | Guitarra Naranja |
| Al presionar, el pin se lee en | alto | alto | bajo |
| Traste verde | GPIO35 | GPIO13 | GPIO13 |
| Traste rojo | GPIO32 | GPIO14 | GPIO14 |
| Traste amarillo | GPIO33 | GPIO27 | GPIO27 |
| Traste azul | GPIO25 | GPIO26 | GPIO26 |
| Traste naranja | GPIO26 | GPIO25 | GPIO25 |
| Rasgueo arriba | GPIO14 | GPIO32 | GPIO33 |
| Rasgueo abajo | GPIO27 | GPIO33 | GPIO32 |
| Start | GPIO13 | GPIO35 | GPIO35 |
| Select | GPIO21 | GPIO23 | GPIO34 |
| Extra | GPIO22 | GPIO22 | GPIO23 |

GPIO34 a GPIO39 son solo de entrada y no tienen pull-up interna: un botón en esos pines necesita una resistencia
externa de 10 kΩ.

En la verde y la morada (presionado = alto), un pin sin cablear se lee como presionado todo el tiempo. Si una
guitarra no tiene alguno de los botones, quite su fila de la tabla `entradas[]`.

Si sus cables están en otro orden, cambie el pin de cada fila en `entradas[]`. Para saber en qué pin está cada
botón use el sketch [`BuscarPines`](../BuscarPines/).

## Uso

1. Elija la guitarra con su `#define` y suba `ControlEsp32GuitarraJoystick.ino` (ESP32 Dev Module, librería
   ESP32-BLE-Gamepad 0.8.x).
2. En el teléfono, si la guitarra ya estaba emparejada con un firmware anterior, **olvídela** en los ajustes de
   Bluetooth y emparéjela de nuevo.
3. En Clone Hero asigne cada traste, el rasgueo, Start, Select y el botón extra.

## Monitor serie

A 115200 baudios se imprime:

- El motivo del último reinicio, al arrancar.
- `Conectado` y `Desconectado`.
- `Equipos Bluetooth conectados: N`. La guitarra acepta más de un equipo a la vez; si aparece más de uno, apague
  el Bluetooth del otro.
- Cada pulsador al presionarlo y soltarlo, con el botón HID que envía:
  `Select (GPIO34) presionado, botón HID 8`.

Los pulsadores se muestran aunque no haya teléfono conectado, así que sirve para comprobar el cableado.

## Ajustes

Todos están al inicio del sketch:

| Constante | Para qué sirve |
|---|---|
| `BOTON_PARA_SELECT`, `BOTON_PARA_EXTRA` | Botón HID que envían Select y Extra. |
| `MODO_RASGUEO` | `RASGUEO_CRUCETA` (por defecto) o `RASGUEO_BOTONES`, que envía el rasgueo como `THUMBL`/`THUMBR`. |
| `RASGUEO_TAMBIEN_EN_EJE_Y` | Mueve también el eje Y con el rasgueo. Desactivado: puede contar dos entradas por rasgueo. |
| `ANTIRREBOTE_PRESIONAR_MS`, `ANTIRREBOTE_SOLTAR_MS` | Tiempo que debe mantenerse un cambio para contar (2 ms y 8 ms). |
| `REENVIO_MS` | Cada cuánto se reenvía el estado completo (20 ms), para corregir un reporte perdido. |
| `REGISTRO_DETALLADO` | Imprime cada flanco crudo con su tiempo en microsegundos. Para jugar déjelo en `false`. |
| `TIPO_CONTROL` | `CONTROLLER_TYPE_GAMEPAD` (por defecto) o `CONTROLLER_TYPE_JOYSTICK`. |

Siempre se declaran 15 botones HID, así que cambiar `BOTON_PARA_SELECT`, `BOTON_PARA_EXTRA` o `MODO_RASGUEO` no
obliga a emparejar de nuevo.

El antirrebote está en `Antirrebote.h` y tiene una prueba que corre en la PC: `pruebas/prueba_antirrebote.cpp`.

> Probado en el teléfono con las guitarras naranja y morada. Compila sin advertencias propias (48 % de la flash).
