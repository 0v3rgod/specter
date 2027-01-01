#include "ui/fx_rack.h"

#include <cmath>
#include <cstdio>
#include <iomanip>
#include <map>

#include "core/fx.h"
#include "core/plugins.h"
#include "core/sandbox.h"
#include "ui/eq_view.h"
#include "ui/gr_meter.h"
#include "ui/knob.h"

namespace spook {

class FxRack : public Gtk::Box {
  public:
	FxRack (ARDOUR::Session* s, std::string const& route)
	    : Gtk::Box (Gtk::ORIENTATION_VERTICAL, 6), _s (s), _route (route)
	{
		set_border_width (6);
		set_size_request (-1, 380);
		Gtk::Box* cols = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 12));
		cols->pack_start (*column ("ADICIONAR", _browser, 240), false, false, 0);
		cols->pack_start (*column ("CADEIA + SENDS (de cima para baixo)", _chain, 320), false, false, 0);
		cols->pack_start (*column ("PAINEL DE REGULAGEM", _controls, 480), true, true, 0);
		pack_start (*cols, true, true, 0);
		_status.set_halign (Gtk::ALIGN_START);
		pack_start (_status, false, false, 0);

		_search.set_placeholder_text ("Buscar: eq, comp, reverb…");
		_browser.pack_start (_search, false, false, 0);

		_cat_combo = Gtk::manage (new Gtk::ComboBoxText ());
		_cat_combo->append ("all", "Categoria: todas");
		_cat_combo->append ("eq", "EQ");
		_cat_combo->append ("dyn", "Dinâmica");
		_cat_combo->append ("dist", "Saturação/Dist.");
		_cat_combo->append ("reverb", "Reverb");
		_cat_combo->append ("delay", "Delay");
		_cat_combo->append ("filter", "Filtros");
		_cat_combo->append ("amp", "Amp/Guitarra");
		_cat_combo->append ("instrument", "Instrumentos");
		_cat_combo->append ("metering", "Medição");
		_cat_combo->append ("utility", "Utilitários");
		_cat_combo->set_active (0);
		_cat_combo->set_tooltip_text ("filtrar por categoria detectada do plugin");
		_browser.pack_start (*_cat_combo, false, false, 0);

		_fmt_combo = Gtk::manage (new Gtk::ComboBoxText ());
		_fmt_combo->append ("all", "Formato: todos");
		_fmt_combo->append ("LV2", "LV2");
		_fmt_combo->append ("VST3", "VST3");
		_fmt_combo->set_active (0);
		_browser.pack_start (*_fmt_combo, false, false, 0);

		_place_combo = Gtk::manage (new Gtk::ComboBoxText ());
		_place_combo->append ("Pré-fader");
		_place_combo->append ("Pós-fader");
		_place_combo->set_active (0);
		_place_combo->set_tooltip_text ("posição do novo insert na cadeia");
		_browser.pack_start (*_place_combo, false, false, 0);

		_browser.pack_start (_results, false, false, 0);
		_search.signal_search_changed ().connect (sigc::mem_fun (*this, &FxRack::fill_browser));
		_cat_combo->signal_changed ().connect (sigc::mem_fun (*this, &FxRack::fill_browser));
		_fmt_combo->signal_changed ().connect (sigc::mem_fun (*this, &FxRack::fill_browser));

		if (plugin_list ().empty ()) { plugins_from_cache (); }
		fill_browser ();
		fill_chain ();
		_gr_tick = Glib::signal_timeout ().connect (sigc::mem_fun (*this, &FxRack::on_gr_tick), 100);
	}

	~FxRack () override
	{
		_gr_tick.disconnect ();
	}

	void set_session (ARDOUR::Session* s)
	{
		_s = s;
		_selected = -1;
		_eq_view = nullptr;
		_gr_meter = nullptr;
		fill_browser ();
		fill_chain ();
	}

	void set_route (std::string const& route)
	{
		_route = route;
		_selected = -1;
		fill_chain ();
	}

	std::string const& route () const { return _route; }

	void refresh ()
	{
		fill_chain ();
	}

	void select_plugin (int n)
	{
		const std::vector<fx::Slot> slots = fx::list (_s, _route);
		if (n < 0 || n >= (int) slots.size ()) { return; }
		_selected = n;
		fill_chain ();
	}

	int selected_plugin () const { return _selected; }

  private:
	Gtk::Widget* column (char const* title, Gtk::Box& body, int width)
	{
		Gtk::Box* col = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 6));
		Gtk::Label* l = Gtk::manage (new Gtk::Label (title, Gtk::ALIGN_START));
		Gtk::ScrolledWindow* sw = Gtk::manage (new Gtk::ScrolledWindow ());
		sw->set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
		sw->set_min_content_height (320);
		body.set_orientation (Gtk::ORIENTATION_VERTICAL);
		body.set_spacing (4);
		sw->add (body);
		col->set_size_request (width, 360);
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

	static std::string plugin_bucket (PluginEntry const& e)
	{
		const std::string s = Glib::ustring (e.category + " " + e.name + " " + e.creator).lowercase ();
		auto has = [&] (const char* w) { return s.find (w) != std::string::npos; };
		if (has ("equalizer") || has (" eq") || has ("equaliser")) return "eq";
		if (has ("dynamics") || has ("compressor") || has ("limiter") || has ("gate") ||
		    has ("expander") || has ("deesser") || has ("de-esser") || has ("de esser")) return "dyn";
		if (has ("distortion") || has ("saturation") || has ("clip") || has ("fuzz") || has ("bitcrush")) return "dist";
		if (has ("reverb")) return "reverb";
		if (has ("delay")) return "delay";
		if (has ("filter")) return "filter";
		if (has ("amplifier") || has ("cabinet") || has ("guitar")) return "amp";
		if (has ("synth") || has ("instrument") || has ("fluid") || has ("midi")) return "instrument";
		if (has ("meter") || has ("loudness") || has ("spectrum") || has ("analyzer") || has ("analyser")) return "metering";
		return "utility";
	}

	void fill_browser ()
	{
		_results.set_orientation (Gtk::ORIENTATION_VERTICAL);
		clear (_results);
		const Glib::ustring q = _search.get_text ().lowercase ();
		const std::string cat = _cat_combo ? (std::string) _cat_combo->get_active_id () : "all";
		const std::string fmt = _fmt_combo ? (std::string) _fmt_combo->get_active_id () : "all";
		int shown = 0;
		for (PluginEntry const& e : plugin_list ()) {
			if (e.type != "LV2" && e.type != "VST3") { continue; }
			/* A sandbox do SPECTER só libera plugins conhecidos: não mostrar
			 * botões que só vão falhar ao clicar. O catálogo completo continua
			 * na aba PLUGINS para inspeção/varredura. */
			if (!is_plugin_allowed (e.unique_id)) { continue; }
			if (!fmt.empty () && fmt != "all" && e.type != fmt) { continue; }
			if (!cat.empty () && cat != "all" && plugin_bucket (e) != cat) { continue; }
			if (Glib::ustring (e.name + " " + e.category + " " + e.creator + " " + e.unique_id).lowercase ().find (q) == Glib::ustring::npos) { continue; }
			std::string tag = category_tag (e.category);
			std::string tip = (e.type + " · " + e.category + " · " + e.creator + " · " + e.io).c_str ();
			Gtk::Button* b = button (tag.empty () ? e.name : (tag + " " + e.name),
			                        tag.empty () ? tip.c_str () : (tip + " " + tag).c_str ());
			const std::string uri = e.unique_id;
			b->signal_clicked ().connect ([this, uri] () {
				std::string err;
				const bool post = _place_combo && _place_combo->get_active_row_number () == 1;
				if (fx::add_at (_s, _route, uri, post, err)) {
					_selected = (int) fx::list (_s, _route).size () - 1;
					_status.set_text (post ? "Efeito adicionado pós-fader. Salve a sessão para manter."
					                         : "Efeito adicionado pré-fader. Salve a sessão para manter.");
				} else {
					_status.set_text (err);
				}
				fill_chain ();
			});
			_results.pack_start (*b, false, false, 0);
			if (++shown == 60) { break; }
		}
		if (!shown) {
			_results.pack_start (*Gtk::manage (new Gtk::Label ("Nada na sandbox para este filtro.\n"
			                                                   "Só ACE utilitários estão liberados hoje.")),
			                      false, false, 0);
		}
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
		_send_target = nullptr;
		_send_place = nullptr;
		const std::vector<fx::Slot> slots = fx::list (_s, _route);
		if (_selected < 0 && !slots.empty ()) { _selected = 0; }
		if (_selected >= (int) slots.size ()) { _selected = (int) slots.size () - 1; }
		for (unsigned n = 0; n < slots.size (); ++n) {
			Gtk::Box* block = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 2));

			Gtk::Box* row = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 2));
			Gtk::Button* name = button ((n == (unsigned) _selected ? "▸ " : "") + slots[n].name, "abrir controles");
			name->signal_clicked ().connect ([this, n] () {
				_selected = n;
				fill_controls ();
				later (sigc::mem_fun (*this, &FxRack::fill_chain));
			});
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
			row->pack_start (*name, true, true, 0);
			row->pack_start (*up, false, false, 0);
			row->pack_start (*dn, false, false, 0);
			row->pack_start (*rm, false, false, 0);
			block->pack_start (*row, false, false, 0);

			Gtk::ToggleButton* on = Gtk::manage (new Gtk::ToggleButton (slots[n].enabled ? "LIGADO" : "BYPASS"));
			on->set_active (slots[n].enabled);
			on->set_tooltip_text ("plugin ligado / bypass (texto além da cor)");
			on->signal_toggled ().connect ([this, on, n] () {
				const bool active = on->get_active ();
				fx::bypass (_s, _route, n, active);
				on->set_label (active ? "LIGADO" : "BYPASS");
				later (sigc::mem_fun (*this, &FxRack::fill_controls));
			});
			block->pack_start (*on, true, true, 0);

			_chain.pack_start (*block, false, false, 0);
		}
		if (slots.empty ()) { _chain.pack_start (*Gtk::manage (new Gtk::Label ("Canal sem efeitos.")), false, false, 0); }
		fill_sends ();
		_chain.show_all ();
		fill_controls ();
	}

	void fill_sends ()
	{
		Gtk::Separator* sep = Gtk::manage (new Gtk::Separator (Gtk::ORIENTATION_HORIZONTAL));
		_chain.pack_start (*sep, false, false, 6);
		Gtk::Label* title = Gtk::manage (new Gtk::Label ("SENDS", Gtk::ALIGN_START));
		_chain.pack_start (*title, false, false, 0);

		const std::vector<std::string> targets = fx::send_targets (_s, _route);
		if (targets.empty ()) {
			_chain.pack_start (*Gtk::manage (new Gtk::Label ("Nenhum destino disponível.")), false, false, 0);
		} else {
			Gtk::Box* adder = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 4));
			_send_target = Gtk::manage (new Gtk::ComboBoxText ());
			for (auto const& t : targets) { _send_target->append (t); }
			_send_target->set_active (0);
			_send_target->set_hexpand (true);
			_send_place = Gtk::manage (new Gtk::ComboBoxText ());
			_send_place->append ("Pós-fader");
			_send_place->append ("Pré-fader");
			_send_place->set_active (0);
			Gtk::Button* add = button ("+ SEND", "criar send auxiliar para o destino escolhido");
			add->signal_clicked ().connect ([this] () {
				if (!_send_target || _send_target->get_active_id ().empty () && _send_target->get_active_text ().empty ()) {
					_status.set_text ("escolha o destino do send.");
					return;
				}
				const std::string target = (std::string) _send_target->get_active_text ();
				const bool pre = _send_place && _send_place->get_active_row_number () == 1;
				std::string err;
				if (fx::add_send (_s, _route, target, pre, err)) {
					_status.set_text ("Send criado para " + target + ". Salve a sessão para manter.");
				} else {
					_status.set_text (err);
				}
				later (sigc::mem_fun (*this, &FxRack::fill_chain));
			});
			adder->pack_start (*_send_target, true, true, 0);
			adder->pack_start (*_send_place, false, false, 0);
			adder->pack_start (*add, false, false, 0);
			_chain.pack_start (*adder, false, false, 0);
		}

		const std::vector<fx::SendInfo> sends = fx::sends (_s, _route);
		if (sends.empty ()) {
			_chain.pack_start (*Gtk::manage (new Gtk::Label ("Nenhum send neste canal.")), false, false, 0);
			return;
		}
		for (auto const& info : sends) {
			const unsigned idx = info.index;
			Gtk::Box* block = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 2));

			Gtk::Box* row = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 4));
			Gtk::ToggleButton* on = Gtk::manage (new Gtk::ToggleButton (info.enabled ? "ON" : "OFF"));
			on->set_active (info.enabled);
			on->set_tooltip_text ("send ligado/desligado");
			on->signal_toggled ().connect ([this, on, idx] () {
				const bool active = on->get_active ();
				fx::set_send_enabled (_s, _route, idx, active);
				on->set_label (active ? "ON" : "OFF");
			});
			Gtk::Label* dest = Gtk::manage (new Gtk::Label (info.target + (info.pre_fader ? " · pré" : " · pós"), Gtk::ALIGN_START));
			dest->set_hexpand (true);
			Gtk::Button* rm = button ("✕", "remover send");
			rm->signal_clicked ().connect ([this, idx] () {
				std::string err;
				if (!fx::remove_send (_s, _route, idx, err)) { _status.set_text (err); }
				later (sigc::mem_fun (*this, &FxRack::fill_chain));
			});
			row->pack_start (*on, false, false, 0);
			row->pack_start (*dest, true, true, 0);
			row->pack_start (*rm, false, false, 0);
			block->pack_start (*row, false, false, 0);

			Gtk::Box* gain_row = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 4));
			Gtk::Scale* gain = Gtk::manage (new Gtk::Scale (Gtk::ORIENTATION_HORIZONTAL));
			gain->set_draw_value (false);
			gain->set_digits (1);
			gain->set_range (-60.0, std::max (6.0, info.gain_db));
			gain->set_increments (0.5, 6.0);
			gain->set_value (info.gain_db);
			gain->set_hexpand (true);
			gain->set_tooltip_text ("nível do send em dB (fader horizontal)");
			char buf[32];
			std::snprintf (buf, sizeof (buf), "%+.1f dB", info.gain_db);
			Gtk::Label* val = Gtk::manage (new Gtk::Label (buf, Gtk::ALIGN_CENTER));
			val->set_width_chars (9);
			gain->signal_value_changed ().connect ([this, gain, val, idx] () {
				const double db = gain->get_value ();
				fx::set_send_gain (_s, _route, idx, db);
				char b[32];
				std::snprintf (b, sizeof (b), "%+.1f dB", db);
				val->set_text (b);
			});
			gain_row->pack_start (*gain, true, true, 0);
			gain_row->pack_start (*val, false, false, 0);
			block->pack_start (*gain_row, false, false, 0);
			_chain.pack_start (*block, false, false, 0);
		}
	}

	void reorder (unsigned n, int delta)
	{
		std::string err;
		if (fx::move (_s, _route, n, delta, err)) { _selected = (int) n + delta; }
		else if (!err.empty ()) { _status.set_text (err); }
		later (sigc::mem_fun (*this, &FxRack::fill_chain));
	}

	static std::string format_param_value (fx::Param const& p, double v)
	{
		char buf[64];
		const double range = std::abs ((double) p.upper - (double) p.lower);
		if (p.integer || range >= 1000.0) {
			std::snprintf (buf, sizeof (buf), "%.0f", v);
		} else if (range >= 10.0) {
			std::snprintf (buf, sizeof (buf), "%.1f", v);
		} else {
			std::snprintf (buf, sizeof (buf), "%.2f", v);
		}
		std::string text (buf);
		if (!p.unit.empty ()) { text += " " + p.unit; }
		return text;
	}

	static std::string format_eq_band (fx::EqBand const& b)
	{
		char buf[192];
		const char* freq_unit = b.frequency >= 1000.0f ? "kHz" : "Hz";
		const double freq = b.frequency >= 1000.0f ? b.frequency / 1000.0 : b.frequency;
		if (b.has_q) {
			std::snprintf (buf, sizeof (buf), "EQ %s: %.2f %s · %+.1f dB · Q %.2f%s",
			               b.label.c_str (), freq, freq_unit, (double) b.gain,
			               (double) b.q, b.enabled ? "" : " (off)");
		} else {
			std::snprintf (buf, sizeof (buf), "EQ %s: %.2f %s · %+.1f dB%s",
			               b.label.c_str (), freq, freq_unit, (double) b.gain,
			               b.enabled ? "" : " (off)");
		}
		return buf;
	}

	/* Único caminho de escrita dos controles: grava no plugin e sincroniza
	 * knob, rótulo, checkbox e curva sem gerar laço de sinais. */
	void apply_param (unsigned port, double v)
	{
		if (_selected < 0) { return; }
		fx::set (_s, _route, (unsigned) _selected, port, (float) v);

		auto itp = _params_by_port.find (port);
		if (itp != _params_by_port.end ()) {
			auto itv = _param_values.find (port);
			if (itv != _param_values.end ()) {
				itv->second->set_text (format_param_value (itp->second, v));
			}
		}
		auto itk = _knobs.find (port);
		if (itk != _knobs.end () && std::abs (itk->second->get_value () - v) > 1e-12) {
			itk->second->set_value (v, false);
		}
		auto itt = _param_toggles.find (port);
		if (itt != _param_toggles.end ()) {
			itt->second->set_active (v > 0.5);
		}
		if (_eq_view) { _eq_view->update_band_from_param (port, v); }
	}

	bool on_gr_tick ()
	{
		if (!get_mapped ()) { return true; }
		if (_gr_meter && _selected >= 0) {
			float gr = 0.0f;
			const bool ok = fx::gain_reduction (_s, _route, (unsigned) _selected, gr);
			_gr_meter->set_reading (ok ? (double) gr : 0.0, ok);
		}
		return true;
	}

	void fill_controls ()
	{
		clear (_controls);
		_eq_view = nullptr;
		_gr_meter = nullptr;
		_knobs.clear ();
		_param_values.clear ();
		_param_toggles.clear ();
		_params_by_port.clear ();
		if (_selected < 0) { return; }
		const unsigned n = _selected;

		const std::vector<fx::Slot> slots = fx::list (_s, _route);
		if (n >= slots.size ()) { return; }
		const std::vector<fx::Param> params = fx::params (_s, _route, n);
		for (auto const& p : params) { _params_by_port[p.port] = p; }

		/* Cabeçalho do plugin selecionado (+ GR quando o plugin publica). */
		Gtk::Box* header = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 8));
		Gtk::Label* pname = Gtk::manage (new Gtk::Label ("", Gtk::ALIGN_START));
		pname->set_markup ("<b>" + Glib::Markup::escape_text (slots[n].name) + "</b>");
		Gtk::Label* pstate = Gtk::manage (new Gtk::Label (slots[n].enabled ? "LIGADO" : "BYPASS", Gtk::ALIGN_START));
		header->pack_start (*pname, false, false, 0);
		header->pack_start (*pstate, false, false, 0);
		float gr = 0.0f;
		if (fx::gain_reduction (_s, _route, n, gr)) {
			_gr_meter = Gtk::manage (new GainReductionMeter ());
			_gr_meter->set_reading ((double) gr, true);
			_gr_meter->set_hexpand (true);
			header->pack_start (*_gr_meter, true, true, 0);
		}
		_controls.pack_start (*header, false, false, 0);

		/* Presets do próprio plugin: carregar atualiza os widgets na hora. */
		const std::vector<std::string> plugin_presets = fx::presets (_s, _route, n);
		if (!plugin_presets.empty ()) {
			Gtk::Box* prow = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 6));
			prow->pack_start (*Gtk::manage (new Gtk::Label ("Preset do plugin:", Gtk::ALIGN_START)), false, false, 0);
			Gtk::ComboBoxText* pcombo = Gtk::manage (new Gtk::ComboBoxText ());
			for (auto const& label : plugin_presets) { pcombo->append (label); }
			pcombo->set_active (0);
			pcombo->set_hexpand (true);
			Gtk::Button* pload = button ("Carregar", "aplicar o preset do plugin e atualizar os controles");
			pload->signal_clicked ().connect ([this, pcombo, n] () {
				const std::string label = (std::string) pcombo->get_active_text ();
				std::string err;
				if (label.empty () || !fx::load_preset (_s, _route, n, label, err)) {
					_status.set_text (err.empty () ? "escolha um preset." : err);
					return;
				}
				_status.set_text ("preset aplicado: " + label);
				fill_controls ();
			});
			prow->pack_start (*pcombo, true, true, 0);
			prow->pack_start (*pload, false, false, 0);
			_controls.pack_start (*prow, false, false, 0);
		}

		/* Curva de EQ ligada aos mesmos parâmetros dos knobs abaixo. */
		const std::vector<fx::EqBand> eq_bands = fx::eq_bands (params);
		if (!eq_bands.empty ()) {
			_eq_view = Gtk::manage (new EqView ());
			_eq_view->set_bands (eq_bands);
			_eq_view->set_sensitive (slots[n].enabled);
			_eq_view->set_hexpand (true);
			_eq_view->signal_band_changed ().connect ([this] (int, fx::EqBand const& b) {
				if (b.has_freq) { apply_param (b.freq_port, b.frequency); }
				if (b.has_gain) { apply_param (b.gain_port, b.gain); }
				if (b.has_q) { apply_param (b.q_port, b.q); }
				if (b.has_enable) { apply_param (b.enable_port, b.enabled ? 1.0 : 0.0); }
				_status.set_text (format_eq_band (b));
			});
			_eq_view->signal_band_selected ().connect ([this] (int idx) {
				if (_eq_view && idx >= 0 && idx < (int) _eq_view->bands ().size ()) {
					_status.set_text (format_eq_band (_eq_view->bands ()[idx]));
				}
			});
			_controls.pack_start (*_eq_view, true, false, 6);
		}

		Gtk::Grid* grid = Gtk::manage (new Gtk::Grid ());
		grid->set_row_spacing (8);
		grid->set_column_spacing (6);
		grid->set_column_homogeneous (true);
		grid->set_hexpand (true);

		int col = 0;
		int row = 0;
		for (fx::Param const& p : params) {
			const unsigned port = p.port;
			Gtk::Box* panel = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 4));
			panel->set_size_request (92, -1);

			Gtk::Label* title = Gtk::manage (new Gtk::Label (p.label, Gtk::ALIGN_CENTER));
			title->set_ellipsize (Pango::ELLIPSIZE_END);
			title->set_tooltip_text (p.label + (p.unit.empty () ? "" : " [" + p.unit + "]"));
			panel->pack_start (*title, false, false, 0);

			if (p.toggled) {
				Gtk::CheckButton* c = Gtk::manage (new Gtk::CheckButton ("ativo"));
				c->set_halign (Gtk::ALIGN_CENTER);
				c->set_active (p.value > 0.5f);
				_param_toggles[port] = c;
				c->signal_toggled ().connect ([this, c, port] () {
					apply_param (port, c->get_active () ? 1.0 : 0.0);
				});
				panel->pack_start (*c, false, false, 0);
			} else if (!p.points.empty () && p.integer) {
				Gtk::ComboBoxText* c = Gtk::manage (new Gtk::ComboBoxText ());
				std::vector<float> values;
				for (auto const& pt : p.points) {
					c->append (pt.first);
					values.push_back (pt.second);
					if (std::fabs (pt.second - p.value) < 0.5f) { c->set_active ((int) values.size () - 1); }
				}
				c->signal_changed ().connect ([this, c, values, port] () {
					const int i = c->get_active_row_number ();
					if (i >= 0) { apply_param (port, values[i]); }
				});
				panel->pack_start (*c, false, false, 0);
			} else {
				Gtk::Label* val = Gtk::manage (new Gtk::Label (format_param_value (p, p.value), Gtk::ALIGN_CENTER));
				const bool bipolar = p.lower < 0.0f && p.upper > 0.0f && std::abs (p.normal) < 1e-6f;
				Knob* knob = Gtk::manage (new Knob ((double) p.lower, (double) p.upper,
				                                     (double) p.value, (double) p.normal,
				                                     p.logarithmic, p.integer, bipolar));
				knob->set_size_request (68, 68);
				knob->set_halign (Gtk::ALIGN_CENTER);
				knob->set_tooltip_text (
					p.label + " · arrastar na vertical · Shift = ajuste fino · "
					"duplo clique = padrão (" + format_param_value (p, p.normal) + ")");
				std::string lbl = p.label;
				std::transform (lbl.begin (), lbl.end (), lbl.begin (), ::tolower);
				if (lbl.find ("threshold") != std::string::npos ||
				    lbl.find ("ratio") != std::string::npos) {
					Gdk::RGBA pink;
					pink.set_rgba (1.0, 0.24, 0.55, 1.0);
					knob->set_accent_color (pink);
				}
				_param_values[port] = val;
				_knobs[port] = knob;
				knob->signal_value_changed ().connect ([this, port] (double v) {
					apply_param (port, v);
				});
				panel->pack_start (*knob, false, false, 0);
				panel->pack_start (*val, false, false, 0);
			}

			grid->attach (*panel, col, row, 1, 1);
			if (++col == 3) { col = 0; ++row; }
		}

		_controls.pack_start (*grid, false, false, 0);
		_controls.show_all ();
	}

	ARDOUR::Session* _s;
	std::string      _route;
	int              _selected = -1;
	Gtk::Box         _browser, _chain, _controls, _results;
	Gtk::SearchEntry _search;
	Gtk::Label       _status;
	EqView*          _eq_view = nullptr;
	GainReductionMeter* _gr_meter = nullptr;
	Gtk::ComboBoxText* _send_target = nullptr;
	Gtk::ComboBoxText* _send_place = nullptr;
	Gtk::ComboBoxText* _cat_combo = nullptr;
	Gtk::ComboBoxText* _fmt_combo = nullptr;
	Gtk::ComboBoxText* _place_combo = nullptr;
	std::map<unsigned, Knob*> _knobs;
	std::map<unsigned, Gtk::Label*> _param_values;
	std::map<unsigned, Gtk::CheckButton*> _param_toggles;
	std::map<unsigned, fx::Param> _params_by_port;
	sigc::connection _gr_tick;
};

FxRack*
make_fx_rack (ARDOUR::Session* s, std::string const& route)
{
	FxRack* rack = new FxRack (s, route);
	Gtk::manage (rack);
	return rack;
}

Gtk::Widget*
fx_rack_widget (FxRack* rack)
{
	return rack;
}

void
fx_rack_set_session (FxRack* rack, ARDOUR::Session* s)
{
	if (rack) { rack->set_session (s); }
}

void
fx_rack_set_route (FxRack* rack, std::string const& route)
{
	if (rack) { rack->set_route (route); }
}

void
fx_rack_refresh (FxRack* rack)
{
	if (rack) { rack->refresh (); }
}

void
fx_rack_select_plugin (FxRack* rack, int n)
{
	if (rack) { rack->select_plugin (n); }
}

int
fx_rack_selected_plugin (FxRack* rack)
{
	return rack ? rack->selected_plugin () : -1;
}

std::string
fx_rack_route (FxRack* rack)
{
	return rack ? rack->route () : std::string ();
}

void
open_fx_rack (Gtk::Window& parent, ARDOUR::Session* s, std::string const& route)
{
	if (!s) { return; }
	Gtk::Dialog d ("Efeitos · " + route, parent, true);
	d.set_default_size (1120, 640);
	FxRack* rack = make_fx_rack (s, route);
	d.get_content_area ()->pack_start (*rack, true, true, 0);
	d.add_button ("Fechar", Gtk::RESPONSE_CLOSE);
	d.show_all_children ();
	d.run ();
}

} // namespace spook
