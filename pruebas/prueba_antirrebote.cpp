// Prueba en PC del antirrebote de la guitarra (no necesita el ESP32).
//
// Compilar y ejecutar desde la raíz del repositorio:
//   g++ -std=c++17 -O2 -I ControlEsp32GuitarraJoystick pruebas/prueba_antirrebote.cpp -o prueba && ./prueba
//
// Simula la señal de un pulsador milisegundo a milisegundo (con rebotes y picos
// de ruido) y compara tres formas de leerla:
//   - primer commit: lee cada 20 ms y envía cada cambio.
//   - lectura 5 ms : lee cada 5 ms y envía cada cambio (versión anterior).
//   - antirrebote  : lee cada 1 ms con Antirrebote(2 ms presionar, 8 ms soltar).

#include <cstdio>
#include <random>
#include <vector>

#include "Antirrebote.h"

using Senal = std::vector<bool>;  // true = presionado, un valor por ms

struct Resultado
{
    int presiones = 0;
    int sueltas = 0;
    int latenciaPrimeraMs = -1;
    bool estadoFinal = false;
};

Resultado leerCada(const Senal &s, int periodoMs, int faseMs)
{
    Resultado r;
    bool estado = false;
    for (int t = faseMs; t < (int)s.size(); t += periodoMs)
    {
        if (s[t] == estado) continue;
        estado = s[t];
        if (estado)
        {
            if (r.presiones == 0) r.latenciaPrimeraMs = t;
            r.presiones++;
        }
        else r.sueltas++;
    }
    r.estadoFinal = estado;
    return r;
}

Resultado leerConAntirrebote(const Senal &s, int faseMs)
{
    Resultado r;
    Antirrebote a(2, 8);
    for (int t = faseMs; t < (int)s.size(); t++)
    {
        if (!a.actualizar(s[t], (uint32_t)t)) continue;
        if (a.presionado())
        {
            if (r.presiones == 0) r.latenciaPrimeraMs = t;
            r.presiones++;
        }
        else r.sueltas++;
    }
    r.estadoFinal = a.presionado();
    return r;
}

// Rebote: alterna la lectura durante `ms` milisegundos al cambiar de estado.
void rebotar(Senal &s, int inicio, int ms, bool hacia, std::mt19937 &rng)
{
    std::uniform_int_distribution<int> moneda(0, 1);
    for (int i = 0; i < ms && inicio + i < (int)s.size(); i++)
        s[inicio + i] = (i == 0) ? hacia : (moneda(rng) ? hacia : !hacia);
}

// Rasgueos repetidos: `veces` pulsos de `onMs` presionado y `offMs` suelto.
Senal rasgueos(int veces, int onMs, int offMs, int reboteMs, std::mt19937 &rng)
{
    Senal s(50, false);
    for (int k = 0; k < veces; k++)
    {
        const int inicio = (int)s.size();
        s.resize(s.size() + onMs, true);
        rebotar(s, inicio, reboteMs, true, rng);
        const int fin = (int)s.size();
        s.resize(s.size() + offMs, false);
        rebotar(s, fin, reboteMs, false, rng);
    }
    s.resize(s.size() + 50, false);
    return s;
}

// Nota larga: traste sostenido `ms` con picos de ruido de 1–`maxPicoMs` ms.
Senal notaLarga(int ms, int maxPicoMs, std::mt19937 &rng)
{
    Senal s(50, false);
    const int inicio = (int)s.size();
    s.resize(s.size() + ms, true);
    rebotar(s, inicio, 4, true, rng);
    std::uniform_int_distribution<int> separacion(30, 120), largo(1, maxPicoMs);
    for (int t = inicio + 30; t < inicio + ms - 30; t += separacion(rng))
    {
        const int l = largo(rng);
        for (int i = 0; i < l; i++) s[t + i] = false;
    }
    const int fin = (int)s.size();
    s.resize(s.size() + 100, false);
    rebotar(s, fin, 6, false, rng);
    return s;
}

struct Escenario
{
    const char *nombre;
    int presionesEsperadas;
    int sueltasEsperadas;
    Senal (*crear)(std::mt19937 &);
};

int main()
{
    const Escenario escenarios[] = {
        {"30 rasgueos limpios, semicorcheas a 250 BPM", 30, 30,
         [](std::mt19937 &r) { return rasgueos(30, 30, 30, 0, r); }},
        {"30 rasgueos con rebote de 5 ms", 30, 30,
         [](std::mt19937 &r) { return rasgueos(30, 30, 30, 5, r); }},
        {"30 rasgueos con rebote de 10 ms (microswitch gastado)", 30, 30,
         [](std::mt19937 &r) { return rasgueos(30, 30, 30, 10, r); }},
        {"40 rasgueos a 300 BPM con rebote de 3 ms", 40, 40,
         [](std::mt19937 &r) { return rasgueos(40, 25, 25, 3, r); }},
        {"Nota larga de 3 s con picos de ruido de 1-5 ms", 1, 1,
         [](std::mt19937 &r) { return notaLarga(3000, 5, r); }},
    };

    const int PRUEBAS = 500;
    bool todoBien = true;

    for (const Escenario &e : escenarios)
    {
        int falloPrimer = 0, fallo5 = 0, falloNuevo = 0;
        int peorNuevoLatencia = 0;
        long sumaLatPrimer = 0, sumaLat5 = 0, sumaLatNuevo = 0;

        for (int semilla = 0; semilla < PRUEBAS; semilla++)
        {
            std::mt19937 rng(semilla);
            const Senal s = e.crear(rng);
            const int fase20 = semilla % 20, fase5 = semilla % 5;

            const Resultado a = leerCada(s, 20, fase20);
            const Resultado b = leerCada(s, 5, fase5);
            const Resultado c = leerConAntirrebote(s, 0);

            auto mal = [&](const Resultado &x) {
                return x.presiones != e.presionesEsperadas ||
                       x.sueltas != e.sueltasEsperadas || x.estadoFinal;
            };
            falloPrimer += mal(a);
            fallo5 += mal(b);
            falloNuevo += mal(c);

            // Latencia respecto del primer ms presionado (t = 50).
            sumaLatPrimer += a.latenciaPrimeraMs - 50;
            sumaLat5 += b.latenciaPrimeraMs - 50;
            sumaLatNuevo += c.latenciaPrimeraMs - 50;
            if (c.latenciaPrimeraMs - 50 > peorNuevoLatencia) peorNuevoLatencia = c.latenciaPrimeraMs - 50;
        }

        std::printf("\n%s\n", e.nombre);
        std::printf("  %-14s  %-26s  %s\n", "método", "pruebas con error", "latencia media al presionar");
        std::printf("  %-15s  %4d de %d %13s  %5.1f ms\n", "primer commit", falloPrimer, PRUEBAS, "", sumaLatPrimer / (double)PRUEBAS);
        std::printf("  %-15s  %4d de %d %13s  %5.1f ms\n", "lectura 5 ms", fallo5, PRUEBAS, "", sumaLat5 / (double)PRUEBAS);
        std::printf("  %-14s  %4d de %d %13s  %5.1f ms (peor %d ms)\n", "antirrebote", falloNuevo, PRUEBAS, "", sumaLatNuevo / (double)PRUEBAS, peorNuevoLatencia);

        if (falloNuevo != 0) todoBien = false;
    }

    std::printf("\n%s\n", todoBien ? "OK: el antirrebote no falló en ninguna prueba."
                                   : "FALLO: el antirrebote tuvo errores.");
    return todoBien ? 0 : 1;
}
