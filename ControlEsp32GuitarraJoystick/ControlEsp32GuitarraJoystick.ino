/*
 * Guitarra inalámbrica para Clone Hero con ESP32 (Bluetooth LE) — versión joystick
 *
 * Variante pensada para teléfonos Android. La versión original enviaba los 9
 * pulsadores como botones HID 1 a 9, y Android traduce esos números a teclas
 * fijas: el 3 llega como BUTTON_C, el 6 como BUTTON_Z y el 9 como BUTTON_L2.
 * Muchos juegos de Android ignoran esas teclas, por eso algunos botones «no
 * existían» en el teléfono.
 *
 * Aquí la guitarra se anuncia como un control con joystick:
 *   - El rasgueo mueve la cruceta (hat / D-pad), igual que las guitarras de
 *     Xbox 360 que Clone Hero ya conoce.
 *   - Los trastes, el botón extra y el menú usan botones estándar de Android:
 *     A, B, X, Y, L1, R1 y Start. Los pulsadores Select y Extra envían los
 *     botones que digan BOTON_PARA_SELECT y BOTON_PARA_EXTRA, porque SELECT
 *     no llegó al teléfono en las pruebas.
 *   - Cada pulsador pasa por un antirrebote (Antirrebote.h) para que un rebote
 *     no cuente como doble rasgueo ni corte una nota larga.
 *
 * Librería: ESP32-BLE-Gamepad (lemmingDev) 0.8.x, que instala NimBLE-Arduino.
 *
 * Nota de hardware: GPIO34 a GPIO39 son solo de entrada y NO tienen pull-up
 * interna. Un botón en esos pines necesita una resistencia externa de 10 kΩ.
 *
 * El botón 10 usa GPIO23. No use GPIO12: es pin de arranque y, con la pull-up
 * interna activa, un reinicio por watchdog lo deja en alto y el ESP32 entra en
 * un ciclo de reinicios con «csum err».
 */

#include <Arduino.h>
#include <BleGamepad.h>  // https://github.com/lemmingDev/ESP32-BLE-Gamepad
#include <NimBLEDevice.h>  // Para saber cuántos equipos están conectados

#include "Antirrebote.h"

// ---------------------------------------------------------------------------
// Elija la guitarra que va a programar: deje sin comentar UNA sola línea.
// Cada guitarra tiene su nombre Bluetooth, su cableado y sus pines más abajo.
// ---------------------------------------------------------------------------
// #define GUITARRA_VERDE
#define GUITARRA_MORADA
// #define GUITARRA_NARANJA

// Tipo de dispositivo HID. CONTROLLER_TYPE_GAMEPAD hace que Android traduzca
// los botones a A, B, X, Y, L1, Select y Start. Con CONTROLLER_TYPE_JOYSTICK
// los botones llegan como BUTTON_1..BUTTON_16, que muchos juegos tampoco leen;
// cámbielo solo si su teléfono funciona mejor así.
const uint8_t TIPO_CONTROL = CONTROLLER_TYPE_GAMEPAD;

// Antirrebote: un cambio solo cuenta si se mantiene este tiempo seguido.
// Presionar se confirma rápido (latencia) y soltar más lento (evita rasgueos
// dobles y notas largas cortadas). Probado en pruebas/prueba_antirrebote.cpp
// y con señales grabadas de la guitarra verde.
const uint16_t ANTIRREBOTE_PRESIONAR_MS = 2;
const uint16_t ANTIRREBOTE_SOLTAR_MS = 8;

// Además de enviar cada cambio, se reenvía el estado completo cada este tiempo.
// La librería no avisa si un envío Bluetooth falla; con el reenvío, un reporte
// perdido se corrige solo en vez de dejar una nota cortada o pegada.
const uint32_t REENVIO_MS = 20;

// Cómo se envía el rasgueo:
//   RASGUEO_CRUCETA: cruceta arriba/abajo (como las guitarras de Xbox 360).
//   RASGUEO_BOTONES: botones THUMBL/THUMBR, como el primer commit enviaba el
//                    rasgueo.
enum ModoRasgueo : uint8_t { RASGUEO_CRUCETA, RASGUEO_BOTONES };
const ModoRasgueo MODO_RASGUEO = RASGUEO_CRUCETA;

// Con la cruceta, mover también el eje Y. Clone Hero o Android pueden recibir
// dos entradas por cada rasgueo, por eso está desactivado.
const bool RASGUEO_TAMBIEN_EN_EJE_Y = false;

// Registro para diagnóstico por el monitor serie (115200). Imprime con su
// tiempo en microsegundos cada flanco crudo de cada pin («E índice nivel µs»)
// y cada cambio que el antirrebote acepta y envía («A índice estado µs»).
// Para jugar normal déjelo en false: así se imprime el nombre y el GPIO de
// cada pulsador («Select (GPIO34) presionado»).
const bool REGISTRO_DETALLADO = false;

// Números de botón HID y la tecla en que los convierte Android.
const uint8_t BTN_A = 1;
const uint8_t BTN_B = 2;
const uint8_t BTN_X = 4;
const uint8_t BTN_Y = 5;
const uint8_t BTN_L1 = 7;
const uint8_t BTN_R1 = 8;
const uint8_t BTN_SELECT = 11;
const uint8_t BTN_START = 12;
const uint8_t BTN_L2 = 9;
const uint8_t BTN_R2 = 10;
const uint8_t BTN_THUMBL = 14;  // Rasgueo arriba en RASGUEO_BOTONES
const uint8_t BTN_THUMBR = 15;  // Rasgueo abajo en RASGUEO_BOTONES
// Siempre se declaran 15 botones, así cambiar de botón o de modo de rasgueo
// no cambia el descriptor HID y no hace falta emparejar de nuevo.
const uint8_t NUM_BOTONES_HID = 15;

// Botón HID que envían los pulsadores Select y Extra. Probado en el teléfono:
//   - BTN_SELECT (11) y BTN_THUMBL (14): no llegan al teléfono.
//   - BTN_R2 (10): llega al teléfono, pero el juego no lo reconoce.
//   - BTN_L1 (7): llega y el juego lo reconoce (traste naranja).
// Por eso Select usa R1, el gemelo de L1, y Extra pasa a R2. No deben
// compartir botón: al soltar uno se soltaría también el otro.
const uint8_t BOTON_PARA_SELECT = BTN_R1;
const uint8_t BOTON_PARA_EXTRA = BTN_R2;
static_assert(BOTON_PARA_SELECT != BOTON_PARA_EXTRA, "Select y Extra no pueden compartir botón HID");
static_assert(MODO_RASGUEO != RASGUEO_BOTONES ||
                  (BOTON_PARA_SELECT != BTN_THUMBL && BOTON_PARA_SELECT != BTN_THUMBR),
              "Con RASGUEO_BOTONES, THUMBL y THUMBR ya los usa el rasgueo");

enum Funcion : uint8_t
{
    TRASTE,           // Botón normal
    RASGUEO_ARRIBA,   // Cruceta arriba
    RASGUEO_ABAJO,    // Cruceta abajo
    CRUCETA_IZQUIERDA,  // Botón que se envía como cruceta izquierda
    CRUCETA_DERECHA     // Botón que se envía como cruceta derecha
};

struct Entrada
{
    uint8_t pin;
    Funcion funcion;
    uint8_t boton;  // Botón HID (solo se usa con TRASTE)
    const char *nombre;
};

// Configuración de cada guitarra. Si sus cables están en otro orden, cambie
// el pin de cada fila; el resto del programa no necesita cambios.
//
// PRESIONADO_ES_ALTO: true si al presionar un botón el pin se lee en alto.
// Con pulsadores a GND normalmente abiertos es false; con contactos
// normalmente cerrados a GND es true.
#if defined(GUITARRA_VERDE)
// Nombre distinto al de la versión de botones, para que el teléfono no
// reutilice el emparejamiento anterior (que guarda el descriptor HID viejo).
BleGamepad bleGamepad("Guitarra Verde");
const bool PRESIONADO_ES_ALTO = true;
const Entrada entradas[] = {
    {35, TRASTE, BTN_A, "Verde"},        // Solo entrada: necesita resistencia externa de 10 kΩ
    {32, TRASTE, BTN_B, "Rojo"},
    {33, TRASTE, BTN_Y, "Amarillo"},
    {25, TRASTE, BTN_X, "Azul"},
    {26, TRASTE, BTN_L1, "Naranja"},
    {14, RASGUEO_ARRIBA, 0, "Rasgueo arriba"},
    {27, RASGUEO_ABAJO, 0, "Rasgueo abajo"},
    {13, TRASTE, BTN_START, "Start"},
    {21, TRASTE, BOTON_PARA_SELECT, "Select"},
    {22, TRASTE, BOTON_PARA_EXTRA, "Extra"},       // P. ej. Star Power
};
#elif defined(GUITARRA_MORADA)
BleGamepad bleGamepad("Guitarra Morada");
const bool PRESIONADO_ES_ALTO = true;
const Entrada entradas[] = {
    {13, TRASTE, BTN_A, "Verde"},
    {14, TRASTE, BTN_B, "Rojo"},
    {27, TRASTE, BTN_Y, "Amarillo"},
    {26, TRASTE, BTN_X, "Azul"},
    {25, TRASTE, BTN_L1, "Naranja"},
    {32, RASGUEO_ARRIBA, 0, "Rasgueo arriba"},
    {33, RASGUEO_ABAJO, 0, "Rasgueo abajo"},
    {35, TRASTE, BTN_START, "Start"},    // Solo entrada: necesita resistencia externa de 10 kΩ
    {23, TRASTE, BOTON_PARA_SELECT, "Select"},
    // El juego del teléfono no reconoce R2, así que aquí Extra va por la
    // cruceta. Para probar la otra dirección use CRUCETA_DERECHA.
    {22, CRUCETA_IZQUIERDA, 0, "Extra"},
};
#elif defined(GUITARRA_NARANJA)
// Pulsadores normalmente abiertos a GND: presionado se lee en bajo.
BleGamepad bleGamepad("Guitarra Naranja");
const bool PRESIONADO_ES_ALTO = false;
const Entrada entradas[] = {
    {13, TRASTE, BTN_A, "Verde"},
    {14, TRASTE, BTN_B, "Rojo"},
    {27, TRASTE, BTN_Y, "Amarillo"},
    {26, TRASTE, BTN_X, "Azul"},
    {25, TRASTE, BTN_L1, "Naranja"},
    {33, RASGUEO_ARRIBA, 0, "Rasgueo arriba"},
    {32, RASGUEO_ABAJO, 0, "Rasgueo abajo"},
    {35, TRASTE, BTN_START, "Start"},    // Solo entrada: necesita resistencia externa de 10 kΩ
    {34, TRASTE, BOTON_PARA_SELECT, "Select"},  // Solo entrada: necesita resistencia externa de 10 kΩ
    {23, TRASTE, BOTON_PARA_EXTRA, "Extra"},       // P. ej. Star Power
};
#else
#error "Elija una guitarra con #define GUITARRA_... al inicio del sketch"
#endif
const uint8_t NUM_ENTRADAS = sizeof(entradas) / sizeof(entradas[0]);

const int16_t EJE_MIN = -32767;
const int16_t EJE_CENTRO = 0;
const int16_t EJE_MAX = 32767;

Antirrebote filtros[NUM_ENTRADAS];
uint8_t nivelCrudo[NUM_ENTRADAS];  // Para REGISTRO_DETALLADO
bool rasgueoArriba = false;
bool rasgueoAbajo = false;
bool crucetaIzquierda = false;
bool crucetaDerecha = false;
bool estabaConectado = false;

// Calcula la cruceta a partir del rasgueo (arriba/abajo) y de los botones que
// van por la cruceta (izquierda/derecha). Si se sostiene uno de esos botones
// mientras se rasguea, la cruceta sale en diagonal.
void actualizarCruceta()
{
    // -1 arriba o izquierda, 0 centro, +1 abajo o derecha. Dos direcciones
    // opuestas a la vez se anulan.
    int8_t vertical = (rasgueoAbajo ? 1 : 0) - (rasgueoArriba ? 1 : 0);
    const int8_t horizontal = (crucetaDerecha ? 1 : 0) - (crucetaIzquierda ? 1 : 0);

    if (MODO_RASGUEO == RASGUEO_BOTONES)
    {
        if (rasgueoArriba) bleGamepad.press(BTN_THUMBL);
        else bleGamepad.release(BTN_THUMBL);
        if (rasgueoAbajo) bleGamepad.press(BTN_THUMBR);
        else bleGamepad.release(BTN_THUMBR);
        vertical = 0;  // El rasgueo no mueve la cruceta en este modo
    }

    static const uint8_t DIRECCION[3][3] = {
        {HAT_UP_LEFT, HAT_UP, HAT_UP_RIGHT},
        {HAT_LEFT, HAT_CENTERED, HAT_RIGHT},
        {HAT_DOWN_LEFT, HAT_DOWN, HAT_DOWN_RIGHT},
    };
    bleGamepad.setHat1(DIRECCION[vertical + 1][horizontal + 1]);
    bleGamepad.setY(RASGUEO_TAMBIEN_EN_EJE_Y ? vertical * EJE_MAX : EJE_CENTRO);
}

const char *motivoReinicio()
{
    switch (esp_reset_reason())
    {
    case ESP_RST_POWERON: return "encendido";
    case ESP_RST_EXT: return "pin EN";
    case ESP_RST_SW: return "reinicio por software";
    case ESP_RST_PANIC: return "fallo del programa (panic)";
    case ESP_RST_INT_WDT: return "watchdog de interrupciones";
    case ESP_RST_TASK_WDT: return "watchdog de tareas";
    case ESP_RST_WDT: return "otro watchdog";
    case ESP_RST_DEEPSLEEP: return "salida de deep sleep";
    case ESP_RST_BROWNOUT: return "caída de voltaje (brownout)";
    default: return "desconocido";
    }
}

void setup()
{
    // Búfer grande: imprimir (sobre todo con REGISTRO_DETALLADO) no frena la
    // lectura de los botones.
    Serial.setTxBufferSize(REGISTRO_DETALLADO ? 16384 : 1024);
    Serial.begin(115200);
    delay(200);
    Serial.printf("\nMotivo del último reinicio: %s\n", motivoReinicio());

    for (uint8_t i = 0; i < NUM_ENTRADAS; i++)
    {
        // GPIO34–39 no tienen pull-up interna: usan la resistencia externa.
        pinMode(entradas[i].pin, entradas[i].pin >= 34 ? INPUT : INPUT_PULLUP);
        filtros[i] = Antirrebote(ANTIRREBOTE_PRESIONAR_MS, ANTIRREBOTE_SOLTAR_MS);
    }
    delay(5);
    for (uint8_t i = 0; i < NUM_ENTRADAS; i++)
    {
        nivelCrudo[i] = digitalRead(entradas[i].pin);
        if (REGISTRO_DETALLADO)
            Serial.printf("N %u %s %u\n", i, entradas[i].nombre, nivelCrudo[i]);
    }

    BleGamepadConfiguration config;
    config.setControllerType(TIPO_CONTROL);
    config.setAutoReport(false);  // Los reportes se envían desde loop()
    config.setButtonCount(NUM_BOTONES_HID);
    config.setHatSwitchCount(1);
    // Solo el joystick izquierdo (X e Y). Menos ejes = menos entradas fantasma
    // al asignar controles en Clone Hero.
    config.setWhichAxes(true, true, false, false, false, false, false, false);
    config.setAxesMin(EJE_MIN);
    config.setAxesMax(EJE_MAX);
    bleGamepad.begin(&config);

    // Joystick centrado desde el inicio.
    bleGamepad.setX(EJE_CENTRO);
    bleGamepad.setY(EJE_CENTRO);
    bleGamepad.setHat1(HAT_CENTERED);

    Serial.println("Guitarra joystick lista, esperando conexión Bluetooth...");
}

void loop()
{
    const bool conectado = bleGamepad.isConnected();
    bool cambio = false;

    if (conectado && !estabaConectado)
    {
        // Al conectar se manda el estado actual para que el teléfono no se
        // quede con valores de una sesión anterior.
        cambio = true;
        Serial.println("Conectado");
    }
    else if (!conectado && estabaConectado)
    {
        Serial.println("Desconectado");
    }
    estabaConectado = conectado;

    // La librería sigue anunciando la guitarra después de conectar y acepta
    // hasta 3 equipos a la vez. Si una PC ya emparejada se conecta mientras
    // juega en el teléfono, las dos conexiones se reparten la radio.
    static uint8_t equiposAntes = 0;
    NimBLEServer *servidor = NimBLEDevice::getServer();
    const uint8_t equipos = servidor ? servidor->getConnectedCount() : 0;
    if (equipos != equiposAntes)
    {
        Serial.printf("Equipos Bluetooth conectados: %u%s\n", equipos,
                      equipos > 1 ? "  <-- hay más de uno: apague el Bluetooth del otro" : "");
        equiposAntes = equipos;
    }

    // Los pulsadores se leen y se muestran por el monitor serie aunque no haya
    // teléfono conectado, para poder identificar los pines de la guitarra.
    const uint32_t ahora = millis();
    for (uint8_t i = 0; i < NUM_ENTRADAS; i++)
    {
        const uint8_t nivel = digitalRead(entradas[i].pin);
        if (REGISTRO_DETALLADO && nivel != nivelCrudo[i])
        {
            nivelCrudo[i] = nivel;
            Serial.printf("E %u %u %lu\n", i, nivel, (unsigned long)micros());
        }

        const bool lectura = (nivel == HIGH) == PRESIONADO_ES_ALTO;
        if (!filtros[i].actualizar(lectura, ahora)) continue;

        cambio = true;
        const bool presionado = filtros[i].presionado();

        switch (entradas[i].funcion)
        {
        case TRASTE:
            if (presionado) bleGamepad.press(entradas[i].boton);
            else bleGamepad.release(entradas[i].boton);
            break;
        case RASGUEO_ARRIBA:
            rasgueoArriba = presionado;
            actualizarCruceta();
            break;
        case RASGUEO_ABAJO:
            rasgueoAbajo = presionado;
            actualizarCruceta();
            break;
        case CRUCETA_IZQUIERDA:
            crucetaIzquierda = presionado;
            actualizarCruceta();
            break;
        case CRUCETA_DERECHA:
            crucetaDerecha = presionado;
            actualizarCruceta();
            break;
        }

        if (REGISTRO_DETALLADO)
            Serial.printf("A %u %u %lu\n", i, presionado, (unsigned long)micros());
        else if (entradas[i].funcion == TRASTE)
            Serial.printf("%s (GPIO%u) %s, botón HID %u\n", entradas[i].nombre, entradas[i].pin,
                          presionado ? "presionado" : "suelto", entradas[i].boton);
        else
            Serial.printf("%s (GPIO%u) %s\n", entradas[i].nombre, entradas[i].pin,
                          presionado ? "presionado" : "suelto");
    }

    static uint32_t ultimoEnvio = 0;
    if (conectado && (cambio || ahora - ultimoEnvio >= REENVIO_MS))
    {
        bleGamepad.sendReport();
        ultimoEnvio = ahora;
    }

    delay(1);  // Lectura cada 1 ms; el rebote lo filtra Antirrebote
}
