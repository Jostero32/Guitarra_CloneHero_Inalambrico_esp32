#pragma once

#include <stdint.h>

// Antirrebote por tiempo, con tiempos distintos para presionar y para soltar.
//
// Un cambio solo se acepta si la nueva lectura se mantiene sin interrupción
// durante el tiempo indicado. Presionar se confirma rápido (poca latencia al
// tocar) y soltar se confirma más lento, para que un rebote o un pico de ruido
// mientras se sostiene un traste no corte la nota larga ni genere un segundo
// rasgueo.
//
// No depende de Arduino, así que se puede probar en la PC (ver pruebas/).
class Antirrebote
{
public:
    explicit Antirrebote(uint16_t msPresionar = 2, uint16_t msSoltar = 8)
        : msPresionar_(msPresionar), msSoltar_(msSoltar) {}

    // lecturaPresionado: lo que dice el pin ahora. ahoraMs: millis().
    // Devuelve true si el estado confirmado cambió en esta llamada.
    bool actualizar(bool lecturaPresionado, uint32_t ahoraMs)
    {
        if (lecturaPresionado == estable_)
        {
            esperando_ = false;
            return false;
        }

        if (!esperando_)
        {
            esperando_ = true;
            desdeMs_ = ahoraMs;
        }

        const uint16_t requerido = lecturaPresionado ? msPresionar_ : msSoltar_;
        if ((uint32_t)(ahoraMs - desdeMs_) < requerido) return false;

        estable_ = lecturaPresionado;
        esperando_ = false;
        return true;
    }

    bool presionado() const { return estable_; }

private:
    uint16_t msPresionar_;
    uint16_t msSoltar_;
    bool estable_ = false;
    bool esperando_ = false;
    uint32_t desdeMs_ = 0;
};
