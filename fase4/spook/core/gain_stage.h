/* SPECTER: utilitarios de gain staging da Scarlett (item 18) */
#pragma once

namespace spook {

/* Converte um pico (dBFS, pode ser negativo) no ganho (dB) para atingir
 * -18 dBFS. Se o pico ja esta abaixo de -18, ganho = 0 dB (nada). */
double suggested_gain_db (double peak_db);

/* Converte um valor de ganho (dB) para fator linear (0..1) — para uso
 * em sliders de ganho de plugin. */
double gain_db_to_factor (double gain_db);

/* Converte fator (0..1) para ganho em dB. */
double factor_to_gain_db (double factor);

} // namespace spook