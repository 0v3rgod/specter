#include "ui/fx_rack.h"

#include <cmath>
#include <iomanip>

#include "core/fx.h"
#include "core/plugins.h"
#include "ui/eq_view.h"

namespace spook {
namespace {

class FxRack : public Gtk::Dialog {
  public:
	FxRack (Gtk::Window& parent, ARDOUR::Session* s, std::string const& route)
	    : Gtk::Dialog ("Efeitos · " + route, parent, true), _s (s), _route (route)
	{
		set_default_size (820, 520);
		Gtk::Box* cols = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 12));
		cols->set_border_width (12);
		cols->pack_start (*column ("ADICIONAR", _browser, 250), false, false, 0);
		cols->pack_start (*column ("CADEIA (de cima para baixo)", _chain, 250), false, false, 0);
		cols->pack_start (*column ("CONTROLES", _controls, 250), true, true, 0);
		get_content_area ()->pack_start (*cols, true, true, 0);
		_status.set_halign (Gtk::ALIGN_START);
		get_content_area ()->pack_start (_status, false, false, 6);
		add_button ("Fechar", Gtk::RESPONSE_CLOSE);

		_search.set_placeholder_text ("Buscar: eq, comp, reverb…");
		_browser.pack_start (_search, false, false, 0);
		_browser.pack_start (_results, false, false, 0);
		_search.signal_search_changed ().connect (sigc::mem_fun (*this, &FxRack::fill_browser));

		if (plugin_list ().empty ()) { plugins_from_cache (); }
		fill_browser ();
		fill_chain ();
		show_all_children ();
	}

  private:
	Gtk::Widget* column (char const* title, Gtk::Box& body, int width)
	{
		Gtk::Box* col = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 6));
		Gtk::Label* l = Gtk::manage (new Gtk::Label (title, Gtk::ALIGN_START));
		Gtk::ScrolledWindow* sw = Gtk::manage (new Gtk::ScrolledWindow ());
		sw->set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
		body.set_orientation (Gtk::ORIENTATION_VERTICAL);
		body.set_spacing (4);
		sw->add (body);
		col->set_size_request (width, -1);
		col->pack_start (*l, false, false, 0);
		col->pack_start (*sw, true, true, 0);
		return col;
	}

	static void clear (Gtk::Box& b)
	{
		for (Gtk::Widget* w : b.get_children ()) { delete w; }
	}

	static Gtk::Button* button (Glib::ustring const& text, char const* tip)
	{
		Gtk::Button* b = Gtk::manage (new Gtk::Button (text));
		b->set_tooltip_text (tip);
		return b;
	}

	static std::string category_tag (std::string const& cat)
	{
		if (cat.empty ()) return "";
		/* Tags simples por categoria */
		if (cat.find ("dynamics") != std::string::npos) return "[DYN]";
		if (cat.find ("eq") != std::string::npos) return "[EQ]";
		if (cat.find ("reverb") != std::string::npos) return "[RVB]";
		if (cat.find ("delay") != std::string::npos) return "[DEL]";
		if (cat.find ("filter") != std::string::npos) return "[FLT]";
		if (cat.find ("amp") != std::string::npos) return "[AMP]";
		if (cat.find ("comp") != std::string::npos) return "[COMP]";
		return "";
	}

	void fill_browser ()
	{
		_results.set_orientation (Gtk::ORIENTATION_VERTICAL);
		clear (_results);
		const Glib::ustring q = _search.get_text ().lowercase ();
		int shown = 0;
		for (PluginEntry const& e : plugin_list ()) {
			if (e.type != "LV2" && e.type != "VST3") { continue; }
			if (Glib::ustring (e.name + " " + e.category).lowercase ().find (q) == Glib::ustring::npos) { continue; }
			std::string tag = category_tag (e.category);
			std::string tip = (e.category + " · " + e.io).c_str ();
			Gtk::Button* b = button (e.name, tag.empty () ? tip.c_str () : (tip + " " + tag).c_str ());
			const std::string uri = e.unique_id;
			b->signal_clicked ().connect ([this, uri] () {
				std::string err;
				if (fx::add (_s, _route, uri, err)) {
					_selected = (int) fx::list (_s, _route).size () - 1;
					_status.set_text ("Efeito adicionado. Salve a sessão para manter.");
				} else {
					_status.set_text (err);
				}
				fill_chain ();
			});
			_results.pack_start (*b, false, false, 0);
			if (++shown == 60) { break; }
		}
		if (!shown) { _results.pack_start (*Gtk::manage (new Gtk::Label ("Nada encontrado.")), false, false, 0); }
		_results.show_all ();
	}

	/* Reconstrói depois que o sinal do botão terminar (o botão é destruído). */
	void later (sigc::slot<void> f)
	{
		Glib::signal_idle ().connect_once (sigc::track_obj ([f] () { f (); }, *this));
	}

	void fill_chain ()
	{
		clear (_chain);
		const std::vector<fx::Slot> slots = fx::list (_s, _route);
		if (_selected >= (int) slots.size ()) { _selected = (int) slots.size () - 1; }
		for (unsigned n = 0; n < slots.size (); ++n) {
			Gtk::Box* row = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 2));
			Gtk::CheckButton* on = Gtk::manage (new Gtk::CheckButton ());
			on->set_active (slots[n].enabled);
			on->set_tooltip_text ("ligado / bypass");
			on->signal_toggled ().connect ([this, on, n] () { fx::bypass (_s, _route, n, on->get_active ()); });
			Gtk::Button* name = button (slots[n].name, "abrir controles");
			name->signal_clicked ().connect ([this, n] () { _selected = n; fill_controls (); });
			Gtk::Button* up = button ("↑", "subir");
			Gtk::Button* dn = button ("↓", "descer");
			Gtk::Button* rm = button ("✕", "remover");
			up->signal_clicked ().connect ([this, n] () { reorder (n, -1); });
			dn->signal_clicked ().connect ([this, n] () { reorder (n, 1); });
			rm->signal_clicked ().connect ([this, n] () {
				std::string err;
				if (!fx::remove (_s, _route, n, err)) { _status.set_text (err); }
				_selected = -1;
				later (sigc::mem_fun (*this, &FxRack::fill_chain));
			});
			Gtk::Button* guib = button ("GUI", "abrir GUI nativa do plugin (item 20)");
			guib->signal_clicked ().connect ([this, n] () {
				/* Item 20: GUI nativa — sem suil instalado, cai no painel genérico. */
				_status.set_text ("GUI nativa indisponível (suil não instalado); use o painel genérico.");
			});
			row->pack_start (*on, false, false, 0);
			row->pack_start (*name, true, true, 0);
			row->pack_start (*guib, false, false, 0);
			row->pack_start (*up, false, false, 0);
			row->pack_start (*dn, false, false, 0);
			row->pack_start (*rm, false, false, 0);
			_chain.pack_start (*row, false, false, 0);
		}
		if (slots.empty ()) { _chain.pack_start (*Gtk::manage (new Gtk::Label ("Canal sem efeitos.")), false, false, 0); }
		_chain.show_all ();
		fill_controls ();
	}

	void reorder (unsigned n, int delta)
	{
		std::string err;
		if (fx::move (_s, _route, n, delta, err)) { _selected = (int) n + delta; }
		else if (!err.empty ()) { _status.set_text (err); }
		later (sigc::mem_fun (*this, &FxRack::fill_chain));
	}

	void fill_controls ()
	{
		clear (_controls);
		if (_selected < 0) { return; }
		const unsigned n = _selected;
		for (fx::Param const& p : fx::params (_s, _route, n)) {
			const unsigned port = p.port;
			Gtk::Label* l = Gtk::manage (new Gtk::Label (p.label + (p.unit.empty () ? "" : " [" + p.unit + "]"), Gtk::ALIGN_START));
			_controls.pack_start (*l, false, false, 0);
			if (p.toggled) {
				Gtk::CheckButton* c = Gtk::manage (new Gtk::CheckButton ("ativo"));
				c->set_active (p.value > 0.5f);
				c->signal_toggled ().connect ([this, c, n, port] () { fx::set (_s, _route, n, port, c->get_active () ? 1 : 0); });
				_controls.pack_start (*c, false, false, 0);
			} else if (!p.points.empty () && p.integer) {
				Gtk::ComboBoxText* c = Gtk::manage (new Gtk::ComboBoxText ());
				std::vector<float> values;
				for (auto const& pt : p.points) {
					c->append (pt.first);
					values.push_back (pt.second);
					if (std::fabs (pt.second - p.value) < 0.5f) { c->set_active ((int) values.size () - 1); }
				}
				c->signal_changed ().connect ([this, c, values, n, port] () {
					const int i = c->get_active_row_number ();
					if (i >= 0) { fx::set (_s, _route, n, port, values[i]); }
				});
				_controls.pack_start (*c, false, false, 0);
			} else {
				add_slider (p, n);
			}
		}
  /* Item 4: equalizador grafico Cairo - mostrar se plugin parecer EQ */
  spook::EqView* eq_view = nullptr;
  std::vector<spook::EqBand> eq_bands;
  bool is_eq = false;
  for (fx::Param const& p : fx::params (_s, _route, n)) {
    std::string lbl = p.label;
    std::transform(lbl.begin(), lbl.end(), lbl.begin(), ::tolower);
    if (lbl.find ("eq") != std::string::npos || lbl.find ("frequency") != std::string::npos ||
        lbl.find ("gain") != std::string::npos || lbl.find ("q") != std::string::npos) {
      is_eq = true;
      break;
    }
  }
  if (is_eq) {
    int band_idx = 0;
    for (fx::Param const& p : fx::params (_s, _route, n)) {
      if (band_idx >= 3) break;
      std::string lbl = p.label;
      std::transform(lbl.begin(), lbl.end(), lbl.begin(), ::tolower);
      spook::EqBand b;
      b.label = p.label;
      b.enabled = true;
      if (lbl.find ("frequency") != std::string::npos || lbl.find ("freq") != std::string::npos) {
        b.frequency = std::max (20.0f, std::min (20000.0f, p.value));
        b.gain = 0.0f;
      } else if (lbl.find ("gain") != std::string::npos) {
        b.gain = p.value;
        b.frequency = 1000.0f;
      } else if (lbl.find ("q") != std::string::npos || lbl.find ("bandwidth") != std::string::npos) {
        b.q = p.value;
        b.frequency = 1000.0f;
      } else {
        b.frequency = 1000.0f;
        b.gain = p.value;
      }
      b.q = 1.0f;
      eq_bands.push_back (b);
      band_idx++;
    }
    if (!eq_bands.empty ()) {
      eq_view = new spook::EqView ();
      eq_view->set_bands (eq_bands);
      _controls.pack_start (*eq_view, false, false, 6);
    }
  }
		_controls.show_all ();
	}

	/* Frequências usam escala logarítmica: o slider vai de 0 a 1. */
	void add_slider (fx::Param const& p, unsigned n)
	{
		const bool log = p.logarithmic && p.lower > 0 && p.upper > p.lower;
		const float lo = p.lower, hi = p.upper;
		auto to_pos = [=] (double v) { return log ? std::log (v / lo) / std::log (hi / lo) : v; };
		auto to_val = [=] (double x) { return log ? lo * std::pow (hi / lo, x) : x; };

		Gtk::Box* row = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 4));
		Gtk::Scale* sc = Gtk::manage (new Gtk::Scale (Gtk::ORIENTATION_HORIZONTAL));
		Gtk::Label* val = Gtk::manage (new Gtk::Label (Glib::ustring::format (std::fixed, std::setprecision (2), p.value)));
		val->set_width_chars (9);
		sc->set_draw_value (false);
		sc->set_digits (-1);
		sc->set_range (log ? 0 : lo, log ? 1 : hi);
		sc->set_increments (log ? 0.005 : (hi - lo) / 200, log ? 0.05 : (hi - lo) / 20);
		sc->set_value (to_pos (p.value));
		const unsigned port = p.port;
		const bool integer = p.integer;
		sc->signal_value_changed ().connect ([=] () {
			double v = to_val (sc->get_value ());
			if (integer) { v = std::round (v); }
			fx::set (_s, _route, n, port, v);
			val->set_text (Glib::ustring::format (std::fixed, std::setprecision (2), v));
		});
		Gtk::Button* reset = button ("⟲", "voltar ao padrão");
		const float normal = p.normal;
		reset->signal_clicked ().connect ([=] () { sc->set_value (to_pos (normal)); });
		row->pack_start (*sc, true, true, 0);
		row->pack_start (*val, false, false, 0);
		row->pack_start (*reset, false, false, 0);
		_controls.pack_start (*row, false, false, 0);
	}

	ARDOUR::Session* _s;
	std::string      _route;
	int              _selected = -1;
	Gtk::Box         _browser, _chain, _controls, _results;
	Gtk::SearchEntry _search;
	Gtk::Label       _status;
};

} // namespace

void
open_fx_rack (Gtk::Window& parent, ARDOUR::Session* s, std::string const& route)
{
	if (!s) { return; }
	FxRack d (parent, s, route);
	d.run ();
}

} // namespace spook
