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
bool remove  (ARDOUR::Session*, std::string const& route, unsigned n, std::string& err);
bool bypass  (ARDOUR::Session*, std::string const& route, unsigned n, bool enabled);
bool move    (ARDOUR::Session*, std::string const& route, unsigned n, int delta, std::string& err);
std::vector<Param> params (ARDOUR::Session*, std::string const& route, unsigned n);
bool set     (ARDOUR::Session*, std::string const& route, unsigned n, unsigned port, float v);

} // namespace fx
} // namespace spook
