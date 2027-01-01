/* SPECTER: cadeia de inserts por canal (sem toolkit aqui). */
#pragma once
#include <string>
#include <vector>

#include "ardour/automation_control.h"
#include "ardour/plugin_insert.h"

namespace ARDOUR { class Session; }

namespace spook {
namespace fx {

struct Slot {
	std::string name;
	bool        enabled = true;
};

struct Param {
	unsigned    port = 0;
	std::string label;
	std::string unit;       ///< Unidade do parâmetro (Hz, dB, etc.)
	float       lower = 0, upper = 1, normal = 0, value = 0;
	bool        toggled = false, integer = false, logarithmic = false;
	std::vector<std::pair<std::string, float> > points; /* valores enumerados */
};

std::vector<Slot>  list (ARDOUR::Session*, std::string const& route);
bool add     (ARDOUR::Session*, std::string const& route, std::string const& uri, std::string& err);
bool add_at  (ARDOUR::Session*, std::string const& route, std::string const& uri,
              bool post_fader, std::string& err);
bool remove  (ARDOUR::Session*, std::string const& route, unsigned n, std::string& err);
bool bypass  (ARDOUR::Session*, std::string const& route, unsigned n, bool enabled);
bool move    (ARDOUR::Session*, std::string const& route, unsigned n, int delta, std::string& err);
std::vector<Param> params (ARDOUR::Session*, std::string const& route, unsigned n);
bool set     (ARDOUR::Session*, std::string const& route, unsigned n, unsigned port, float v);
/* Presets do próprio plugin (PluginInsert::load_preset) e busca prática de
 * parâmetros por trecho do nome — base dos presets/macros de voz na UI. */
std::vector<std::string> presets (ARDOUR::Session*, std::string const& route, unsigned n);
bool load_preset (ARDOUR::Session*, std::string const& route, unsigned n,
                  std::string const& label, std::string& err);
bool set_by_label (ARDOUR::Session*, std::string const& route, unsigned n,
                   std::string const& needle, float v);
bool adjust_by_label (ARDOUR::Session*, std::string const& route, unsigned n,
                      std::string const& needle, float delta);

/* Banda de EQ montada a partir dos parâmetros reais do plugin. Os campos
 * has_* dizem quais controles existem: nem todo EQ tem Q ou enable por banda.
 * low/high_shelf são heurísticas pelos nomes (Low/High/L/H) para desenhar a
 * curva; os valores e limites vêm sempre dos descritores do plugin. */
struct EqBand {
	std::string label;
	unsigned freq_port = 0, gain_port = 0, q_port = 0, enable_port = 0;
	bool has_freq = false, has_gain = false, has_q = false, has_enable = false;
	float frequency = 1000.0f, gain = 0.0f, q = 1.0f;
	float freq_lower = 20.0f, freq_upper = 20000.0f, freq_normal = 1000.0f;
	float gain_lower = -20.0f, gain_upper = 20.0f, gain_normal = 0.0f;
	float q_lower = 0.1f, q_upper = 4.0f, q_normal = 1.0f;
	bool enabled = true;
	bool low_shelf = false, high_shelf = false;
};

std::vector<EqBand> eq_bands (std::vector<Param> const& params);

/* Redução de ganho atual (dB, <= 0) quando o plugin a expõe como parâmetro
 * de saída (ex.: ACE Comp/Exp). False se o plugin não publica essa leitura. */
bool gain_reduction (ARDOUR::Session*, std::string const& route, unsigned n, float& gr_db);

/* Sends auxiliares reais do Ardour (InternalSend). */
struct SendInfo {
	unsigned    index = 0;      ///< índice entre os sends acessíveis da rota
	std::string name;           ///< nome do send no Ardour
	std::string target;         ///< rota de destino
	bool        enabled = true;
	bool        pre_fader = false;
	double      gain_db = 0.0;  ///< -60..+6 na UI; <= -60 significa silêncio
};

std::vector<SendInfo> sends (ARDOUR::Session*, std::string const& route);
std::vector<std::string> send_targets (ARDOUR::Session*, std::string const& route);
bool add_send (ARDOUR::Session*, std::string const& route, std::string const& target,
               bool pre_fader, std::string& err);
bool set_send_gain (ARDOUR::Session*, std::string const& route, unsigned n, double db);
bool set_send_enabled (ARDOUR::Session*, std::string const& route, unsigned n, bool enabled);
bool remove_send (ARDOUR::Session*, std::string const& route, unsigned n, std::string& err);

} // namespace fx
} // namespace spook
