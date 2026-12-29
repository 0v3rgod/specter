#include "core/fx.h"
#include "core/sandbox.h"

#include <algorithm>
#include <memory>
#include <new>

#include "ardour/automation_control.h"
#include "ardour/parameter_descriptor.h"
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
	if (r->add_processor (proc, PreFader) != 0) {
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

} // namespace fx
} // namespace spook
