#include "core/fx.h"
#include "core/sandbox.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <new>

#include "ardour/automation_control.h"
#include "ardour/dB.h"
#include "ardour/internal_send.h"
#include "ardour/parameter_descriptor.h"
#include "ardour/send.h"
#include "ardour/plugin.h"
#include "ardour/plugin_types.h"
#include "ardour/plugin_insert.h"
#include "ardour/route.h"
#include "ardour/session.h"

using namespace ARDOUR;

namespace spook {
namespace fx {

namespace {

std::shared_ptr<Route>
find_route (Session* s, std::string const& name)
{
	return s ? s->route_by_name (name) : std::shared_ptr<Route> ();
}

std::shared_ptr<PluginInsert>
insert_at (Session* s, std::string const& route, unsigned n)
{
	std::shared_ptr<Route> r = find_route (s, route);
	if (!r) { return std::shared_ptr<PluginInsert> (); }
	return std::dynamic_pointer_cast<PluginInsert> (r->nth_plugin (n));
}

std::shared_ptr<AutomationControl>
control_of (std::shared_ptr<PluginInsert> const& pi, unsigned port)
{
	return std::dynamic_pointer_cast<AutomationControl> (
	    pi->control (Evoral::Parameter (PluginAutomation, 0, port)));
}

std::string
lower_label (std::string const& s)
{
	std::string out;
	out.reserve (s.size ());
	for (unsigned char c : s) {
		out.push_back ((c >= 'A' && c <= 'Z') ? (char) (c - 'A' + 'a') : (char) c);
	}
	return out;
}

std::vector<std::string>
label_tokens (std::string const& s)
{
	std::vector<std::string> out;
	std::string cur;
	for (unsigned char c : s) {
		unsigned char l = (c >= 'A' && c <= 'Z') ? (unsigned char) (c - 'A' + 'a') : c;
		if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9')) {
			cur.push_back ((char) l);
		} else if (!cur.empty ()) {
			out.push_back (cur);
			cur.clear ();
		}
	}
	if (!cur.empty ()) { out.push_back (cur); }
	return out;
}

bool
has_token (std::vector<std::string> const& tokens, std::string const& w)
{
	return std::find (tokens.begin (), tokens.end (), w) != tokens.end ();
}

bool
has_any_token (std::vector<std::string> const& tokens, std::vector<std::string> const& words)
{
	for (auto const& w : words) {
		if (has_token (tokens, w)) { return true; }
	}
	return false;
}

std::string
join_tokens (std::vector<std::string> const& tokens, std::string const& sep)
{
	std::string out;
	for (size_t i = 0; i < tokens.size (); ++i) {
		if (i) { out += sep; }
		out += tokens[i];
	}
	return out;
}

std::string
pretty_band_label (std::string const& key)
{
	if (key == "l" || key == "low" || key == "lowshelf" || key == "low-shelf") { return "Low"; }
	if (key == "h" || key == "high" || key == "highshelf" || key == "high-shelf") { return "High"; }
	if (!key.empty () && key[0] == '#') { return "Band " + key.substr (1); }
	bool numeric = !key.empty ();
	for (char c : key) {
		if (c < '0' || c > '9') { numeric = false; break; }
	}
	if (numeric) { return "Band " + key; }
	std::string out = key;
	for (char& c : out) {
		if (c == '-') { c = ' '; }
	}
	if (!out.empty () && out[0] >= 'a' && out[0] <= 'z') { out[0] = (char) (out[0] - 'a' + 'A'); }
	return out;
}

float
clamp_value (float v, float lo, float hi)
{
	return std::max (lo, std::min (hi, v));
}

} // namespace

std::vector<Slot>
list (Session* s, std::string const& route)
{
	std::vector<Slot> out;
	for (unsigned n = 0; std::shared_ptr<PluginInsert> pi = insert_at (s, route, n); ++n) {
		Slot slot;
		slot.name    = pi->plugin ()->name ();
		slot.enabled = pi->enabled ();
		out.push_back (slot);
	}
	return out;
}

bool
add (Session* s, std::string const& route, std::string const& uri, std::string& err)
{
	return add_at (s, route, uri, false, err);
}

bool
add_at (Session* s, std::string const& route, std::string const& uri, bool post_fader, std::string& err)
{
	std::shared_ptr<Route> r = find_route (s, route);
	if (!r) { err = "canal não encontrado"; return false; }
	if (!is_plugin_allowed (uri)) { err = "plugin fora da sandbox (não permitido): " + uri; return false; }
	PluginPtr p = find_plugin (*s, uri, ARDOUR::LV2);
	if (!p) { p = find_plugin (*s, uri, ARDOUR::VST3); }
	if (!p) { err = "plugin não carregou: " + uri; return false; }
	/* Os headers do repo (Ardour git) medem 18192 bytes, mas a lib
	 * vendorizada (9.8) aloca 18248 uteis para o PluginInsert: o
	 * construtor dela escreve alem do nosso sizeof e corrompe o heap.
	 * Alocamos com folga e destruimos manualmente via deleter. */
	const size_t slack = 65536;
	void* mem = ::operator new (sizeof (PluginInsert) + slack);
	PluginInsert* raw = new (mem) PluginInsert (*s, *r, p);
	std::shared_ptr<PluginInsert> holder (raw, [mem] (PluginInsert* q) {
		q->~PluginInsert ();
		::operator delete (mem);
	});
	std::shared_ptr<Processor> proc = holder;
	if (r->add_processor (proc, post_fader ? PostFader : PreFader) != 0) {
		err = "o plugin não aceita o número de canais desta trilha";
		return false;
	}
	s->set_dirty ();
	return true;
}

bool
remove (Session* s, std::string const& route, unsigned n, std::string& err)
{
	std::shared_ptr<Route> r = find_route (s, route);
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!r || !pi) { err = "efeito não encontrado"; return false; }
	if (r->remove_processor (pi) != 0) { err = "o motor recusou a remoção"; return false; }
	s->set_dirty ();
	return true;
}

bool
bypass (Session* s, std::string const& route, unsigned n, bool enabled)
{
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!pi) { return false; }
	pi->enable (enabled);
	s->set_dirty ();
	return true;
}

bool
move (Session* s, std::string const& route, unsigned n, int delta, std::string& err)
{
	std::shared_ptr<Route> r = find_route (s, route);
	const int to = (int) n + delta;
	if (!r || to < 0) { return false; }
	std::shared_ptr<PluginInsert> a = insert_at (s, route, n);
	std::shared_ptr<PluginInsert> b = insert_at (s, route, (unsigned) to);
	if (!a || !b) { return false; }

	Route::ProcessorList order;
	r->foreach_processor ([&order] (std::weak_ptr<Processor> w) {
		std::shared_ptr<Processor> p = w.lock ();
		if (p && p->display_to_user ()) { order.push_back (p); }
	});
	Route::ProcessorList::iterator ia = std::find (order.begin (), order.end (), a);
	Route::ProcessorList::iterator ib = std::find (order.begin (), order.end (), b);
	if (ia == order.end () || ib == order.end ()) { return false; }
	std::iter_swap (ia, ib);
	if (r->reorder_processors (order) != 0) { err = "ordem incompatível com os canais"; return false; }
	s->set_dirty ();
	return true;
}

std::vector<Param>
params (Session* s, std::string const& route, unsigned n)
{
	std::vector<Param> out;
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!pi) { return out; }
	std::shared_ptr<Plugin> p = pi->plugin ();
	for (uint32_t i = 0; i < p->parameter_count (); ++i) {
		if (!p->parameter_is_control (i) || !p->parameter_is_input (i)) { continue; }
		ParameterDescriptor d;
		std::shared_ptr<AutomationControl> ac = control_of (pi, i);
		if (p->get_parameter_descriptor (i, d) != 0 || !ac) { continue; }
		Param q;
		q.port        = i;
		q.label       = d.label;
		q.unit        = d.unit == ARDOUR::ParameterDescriptor::HZ ? "Hz" :
				d.unit == ARDOUR::ParameterDescriptor::DB ? "dB" :
				d.unit == ARDOUR::ParameterDescriptor::MIDI_NOTE ? "note" : "";
		q.lower       = d.lower;
		q.upper       = d.upper;
		q.normal      = d.normal;
		q.value       = ac->get_value ();
		q.toggled     = d.toggled;
		q.integer     = d.integer_step;
		q.logarithmic = d.logarithmic;
		if (d.scale_points) {
			for (auto const& sp : *d.scale_points) { q.points.push_back (std::make_pair (sp.first, sp.second)); }
		}
		out.push_back (q);
	}
	return out;
}

bool
set (Session* s, std::string const& route, unsigned n, unsigned port, float v)
{
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	std::shared_ptr<AutomationControl> ac = pi ? control_of (pi, port) : nullptr;
	if (!ac) { return false; }
	ac->set_value (v, PBD::Controllable::NoGroup);
	s->set_dirty ();
	return true;
}

std::vector<std::string>
presets (Session* s, std::string const& route, unsigned n)
{
	std::vector<std::string> out;
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!pi || !pi->plugin ()) { return out; }
	for (auto const& rec : pi->plugin ()->get_presets ()) {
		if (!rec.label.empty ()) { out.push_back (rec.label); }
	}
	return out;
}

bool
load_preset (Session* s, std::string const& route, unsigned n,
             std::string const& label, std::string& err)
{
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!pi || !pi->plugin ()) { err = "efeito não encontrado"; return false; }
	for (auto const& rec : pi->plugin ()->get_presets ()) {
		if (rec.label == label) {
			if (!pi->load_preset (rec)) { err = "o plugin recusou o preset"; return false; }
			s->set_dirty ();
			return true;
		}
	}
	err = "preset não encontrado: " + label;
	return false;
}

bool
set_by_label (Session* s, std::string const& route, unsigned n,
              std::string const& needle, float v)
{
	if (needle.empty ()) { return false; }
	const std::string want = lower_label (needle);
	for (Param const& p : params (s, route, n)) {
		if (lower_label (p.label).find (want) != std::string::npos) {
			return set (s, route, n, p.port, clamp_value (v, p.lower, p.upper));
		}
	}
	return false;
}

bool
adjust_by_label (Session* s, std::string const& route, unsigned n,
                 std::string const& needle, float delta)
{
	if (needle.empty ()) { return false; }
	const std::string want = lower_label (needle);
	for (Param const& p : params (s, route, n)) {
		if (lower_label (p.label).find (want) != std::string::npos) {
			return set (s, route, n, p.port, clamp_value (p.value + delta, p.lower, p.upper));
		}
	}
	return false;
}

std::vector<EqBand>
eq_bands (std::vector<Param> const& params)
{
	enum Role { RoleNone, RoleFreq, RoleGain, RoleQ, RoleEnable };

	struct Accum {
		std::string key;
		EqBand band;
	};

	std::vector<Accum> acc;
	std::map<Role, int> role_count;
	unsigned global_enable_port = 0;
	bool has_global_enable = false;
	float global_enable_value = 1.0f;

	const std::vector<std::string> role_words = {
		"frequency", "freq", "gain", "bandwidth", "bw", "q", "resonance",
		"filter", "enable", "enabled", "on", "off", "active", "band", "banda",
		"mode", "type", "shape", "shelf", "bell", "peaking", "eq"
	};
	const std::vector<std::string> channel_words = {
		"l", "r", "left", "right", "ch1", "ch2", "channel1", "channel2"
	};

	auto find_or_create = [&] (std::string const& key) -> EqBand& {
		for (auto& a : acc) {
			if (a.key == key) { return a.band; }
		}
		Accum a;
		a.key = key;
		a.band.label = pretty_band_label (key);
		acc.push_back (a);
		return acc.back ().band;
	};

	for (Param const& p : params) {
		const std::vector<std::string> tok = label_tokens (p.label);
		Role role = RoleNone;

		if (p.toggled && has_any_token (tok, {"filter", "enable", "enabled", "on", "active"})) {
			role = RoleEnable;
		} else if (!p.toggled && !p.integer &&
		           has_any_token (tok, {"frequency", "freq"}) &&
		           !has_any_token (tok, {"lfo", "rate", "mod", "modulation"}) &&
		           (p.unit == "Hz" || (p.lower >= 5.0f && p.upper >= 1000.0f))) {
			role = RoleFreq;
		} else if (!p.toggled && !p.integer &&
		           has_token (tok, "gain") &&
		           !has_any_token (tok, {"master", "output", "input", "main"}) &&
		           (p.unit == "dB" || (p.lower >= -40.0f && p.upper <= 40.0f))) {
			role = RoleGain;
		} else if (!p.toggled && !p.integer &&
		           has_any_token (tok, {"q", "bandwidth", "bw", "resonance"}) &&
		           p.lower > 0.0f && p.upper <= 100.0f && p.lower < 20.0f) {
			role = RoleQ;
		}
		if (role == RoleNone) { continue; }

		std::vector<std::string> rem;
		for (auto const& t : tok) {
			if (std::find (role_words.begin (), role_words.end (), t) == role_words.end ()) {
				rem.push_back (t);
			}
		}

		if (role == RoleEnable && rem.empty ()) {
			global_enable_port = p.port;
			global_enable_value = p.value;
			has_global_enable = true;
			continue;
		}

		std::string key;
		if (rem.empty ()) {
			key = "#" + std::to_string (role_count[role]++);
		} else {
			if (rem.size () > 1) {
				for (auto it = rem.begin (); it != rem.end (); ) {
					if (has_any_token (rem, channel_words) &&
					    std::find (channel_words.begin (), channel_words.end (), *it) != channel_words.end ()) {
						it = rem.erase (it);
						break;
					}
					++it;
				}
			}
			key = join_tokens (rem, "-");
		}

		EqBand& b = find_or_create (key);
		if (has_token (tok, "low") || has_token (tok, "lowshelf") || has_token (tok, "lowpass") || key == "l") {
			b.low_shelf = true;
			b.high_shelf = false;
		} else if (has_token (tok, "high") || has_token (tok, "highshelf") || has_token (tok, "highpass") || key == "h") {
			b.high_shelf = true;
			b.low_shelf = false;
		}

		switch (role) {
		case RoleFreq:
			if (b.has_freq) { continue; }
			b.has_freq = true;
			b.freq_port = p.port;
			b.frequency = clamp_value (p.value, p.lower, p.upper);
			b.freq_lower = p.lower;
			b.freq_upper = p.upper;
			b.freq_normal = clamp_value (p.normal, p.lower, p.upper);
			break;
		case RoleGain:
			if (b.has_gain) { continue; }
			b.has_gain = true;
			b.gain_port = p.port;
			b.gain = clamp_value (p.value, p.lower, p.upper);
			b.gain_lower = p.lower;
			b.gain_upper = p.upper;
			b.gain_normal = clamp_value (p.normal, p.lower, p.upper);
			break;
		case RoleQ:
			if (b.has_q) { continue; }
			b.has_q = true;
			b.q_port = p.port;
			b.q = clamp_value (p.value, p.lower, p.upper);
			b.q_lower = p.lower;
			b.q_upper = p.upper;
			b.q_normal = clamp_value (p.normal, p.lower, p.upper);
			break;
		case RoleEnable:
			if (b.has_enable) { continue; }
			b.has_enable = true;
			b.enable_port = p.port;
			b.enabled = p.value > 0.5f;
			break;
		default:
			break;
		}
	}

	std::vector<EqBand> out;
	for (auto& a : acc) {
		if (a.band.has_freq && a.band.has_gain) {
			out.push_back (a.band);
		}
	}
	if (has_global_enable && out.size () == 1 && !out[0].has_enable) {
		out[0].has_enable = true;
		out[0].enable_port = global_enable_port;
		out[0].enabled = global_enable_value > 0.5f;
	}
	std::sort (out.begin (), out.end (), [] (EqBand const& a, EqBand const& b) {
		return a.frequency < b.frequency;
	});
	return out;
}

bool
gain_reduction (Session* s, std::string const& route, unsigned n, float& gr_db)
{
	std::shared_ptr<PluginInsert> pi = insert_at (s, route, n);
	if (!pi) { return false; }
	std::shared_ptr<Plugin> p = pi->plugin ();
	if (!p) { return false; }

	for (uint32_t i = 0; i < p->parameter_count (); ++i) {
		if (!p->parameter_is_control (i) || !p->parameter_is_output (i)) { continue; }

		std::string label = p->parameter_label (i);
		ParameterDescriptor d;
		if (label.empty () && p->get_parameter_descriptor (i, d) == 0) {
			label = d.label;
		}
		const std::vector<std::string> tok = label_tokens (label);
		const bool is_gr =
			(has_token (tok, "gain") && has_token (tok, "reduction")) ||
			(tok.size () == 1 && tok[0] == "gr") ||
			join_tokens (tok, "") == "gainreduction";
		if (!is_gr) { continue; }

		const float raw = p->get_parameter (i);
		if (!std::isfinite (raw)) { continue; }
		/* ACE publica a redução como valor positivo (0..45 dB). */
		gr_db = clamp_value (raw >= 0.0f ? -raw : raw, -60.0f, 0.0f);
		return true;
	}
	return false;
}

namespace {

std::shared_ptr<Send>
send_at (std::shared_ptr<Route> const& r, unsigned n)
{
	if (!r) { return std::shared_ptr<Send> (); }
	return std::dynamic_pointer_cast<Send> (r->nth_send (n));
}

} // namespace

std::vector<SendInfo>
sends (Session* s, std::string const& route)
{
	std::vector<SendInfo> out;
	std::shared_ptr<Route> r = find_route (s, route);
	if (!r) { return out; }

	for (unsigned n = 0; std::shared_ptr<Send> snd = send_at (r, n); ++n) {
		SendInfo info;
		info.index = n;
		info.name = r->send_name (n);
		info.enabled = snd->enabled ();
		info.pre_fader = snd->get_pre_fader ();
		if (std::shared_ptr<InternalSend> isnd = std::dynamic_pointer_cast<InternalSend> (snd)) {
			if (std::shared_ptr<Route> target = isnd->target_route ()) {
				info.target = target->name ();
			}
		}
		if (info.target.empty ()) { info.target = info.name; }

		info.gain_db = -60.0;
		if (std::shared_ptr<AutomationControl> gain = r->send_level_controllable (n)) {
			const float coeff = (float) gain->get_value ();
			if (coeff > 0.0f) {
				const double db = (double) accurate_coefficient_to_dB (coeff);
				info.gain_db = std::isfinite (db) ? std::max (-60.0, db) : -60.0;
			}
		}
		out.push_back (info);
	}
	return out;
}

std::vector<std::string>
send_targets (Session* s, std::string const& route)
{
	std::vector<std::string> out;
	if (!s) { return out; }
	std::shared_ptr<RouteList const> routes = s->get_routes ();
	if (!routes) { return out; }
	for (auto const& r : *routes) {
		if (!r || r->name () == route || r->is_master () || r->is_monitor () || r->is_singleton ()) {
			continue;
		}
		out.push_back (r->name ());
	}
	return out;
}

bool
add_send (Session* s, std::string const& route, std::string const& target,
          bool pre_fader, std::string& err)
{
	std::shared_ptr<Route> r = find_route (s, route);
	std::shared_ptr<Route> dest = s ? s->route_by_name (target) : std::shared_ptr<Route> ();
	if (!r) { err = "canal não encontrado"; return false; }
	if (!dest) { err = "destino do send não encontrado: " + target; return false; }
	if (dest == r || dest->is_master () || dest->is_monitor () || dest->is_singleton ()) {
		err = "destino inválido para send";
		return false;
	}

	std::shared_ptr<Processor> before =
		r->before_processor_for_placement (pre_fader ? PreFader : PostFader);
	/* Through Session: it also creates the destination's internal return,
	 * which InternalSend requires before its buffers can be configured. */
	s->add_internal_send (dest, before, r);
	if (sends (s, route).empty ()) {
		err = "o motor recusou a criação do send";
		return false;
	}
	s->set_dirty ();
	return true;
}

bool
set_send_gain (Session* s, std::string const& route, unsigned n, double db)
{
	std::shared_ptr<Route> r = find_route (s, route);
	if (!r) { return false; }
	std::shared_ptr<AutomationControl> gain = r->send_level_controllable (n);
	if (!gain) { return false; }
	gain->set_value ((double) dB_to_coefficient ((float) db), PBD::Controllable::NoGroup);
	s->set_dirty ();
	return true;
}

bool
set_send_enabled (Session* s, std::string const& route, unsigned n, bool enabled)
{
	std::shared_ptr<Route> r = find_route (s, route);
	std::shared_ptr<Send> snd = send_at (r, n);
	if (!snd) { return false; }
	snd->enable (enabled);
	s->set_dirty ();
	return true;
}

bool
remove_send (Session* s, std::string const& route, unsigned n, std::string& err)
{
	std::shared_ptr<Route> r = find_route (s, route);
	std::shared_ptr<Send> snd = send_at (r, n);
	if (!r || !snd) { err = "send não encontrado"; return false; }
	if (r->remove_processor (snd) != 0) { err = "o motor recusou a remoção do send"; return false; }
	s->set_dirty ();
	return true;
}

} // namespace fx
} // namespace spook
