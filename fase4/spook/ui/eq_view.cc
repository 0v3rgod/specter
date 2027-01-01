/* SPECTER: curva de EQ interativa ligada aos parâmetros reais do plugin. */
#include "ui/eq_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <gdk/gdkkeysyms.h>

namespace spook {

namespace {

constexpr double kFreqMin = 20.0;
constexpr double kFreqMax = 20000.0;

struct Rgb {
	double r, g, b;
};

constexpr Rgb kPalette[] = {
	{0.20, 0.88, 0.88}, /* ciano  */
	{1.00, 0.24, 0.55}, /* rosa   */
	{1.00, 0.62, 0.05}, /* laranja*/
	{0.15, 0.88, 0.54}, /* verde  */
	{0.62, 0.52, 1.00}, /* roxo   */
	{1.00, 0.84, 0.25}, /* amarelo*/
};

double smoothstep (double t)
{
	t = std::max (0.0, std::min (1.0, t));
	return t * t * (3.0 - 2.0 * t);
}

std::string format_freq (double f)
{
	char buf[32];
	if (f >= 1000.0) {
		std::snprintf (buf, sizeof (buf), "%.2g kHz", f / 1000.0);
	} else {
		std::snprintf (buf, sizeof (buf), "%.0f Hz", f);
	}
	return buf;
}

} // namespace

EqView::EqView ()
{
	set_can_focus (true);
	set_size_request (440, 190);
	set_tooltip_text ("EQ: arrastar move frequência/ganho · roda muda o Q · "
	                  "Shift = ajuste fino · clique direito = liga/desliga a banda · "
	                  "duplo clique = banda no padrão");
	add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK |
	            Gdk::BUTTON1_MOTION_MASK | Gdk::POINTER_MOTION_MASK |
	            Gdk::SCROLL_MASK | Gdk::SMOOTH_SCROLL_MASK | Gdk::KEY_PRESS_MASK);

	signal_button_press_event ().connect (sigc::mem_fun (*this, &EqView::on_button_press));
	signal_button_release_event ().connect (sigc::mem_fun (*this, &EqView::on_button_release));
	signal_motion_notify_event ().connect (sigc::mem_fun (*this, &EqView::on_motion));
	signal_scroll_event ().connect (sigc::mem_fun (*this, &EqView::on_scroll));
	signal_key_press_event ().connect (sigc::mem_fun (*this, &EqView::on_key_press));
}

EqView::~EqView () = default;

double
EqView::clamp_to (double v, double lo, double hi)
{
	return std::max (lo, std::min (hi, v));
}

void
EqView::set_bands (std::vector<fx::EqBand> const& bands)
{
	_bands = bands;
	_selected = _bands.empty () ? -1 : 0;
	_drag_band = -1;
	queue_draw ();
}

bool
EqView::update_band_from_param (unsigned port, double value)
{
	bool changed = false;
	for (auto& b : _bands) {
		if (b.has_freq && b.freq_port == port && b.has_gain) {
			const double v = clamp_to (value, b.freq_lower, b.freq_upper);
			if (std::abs (v - b.frequency) > 1e-9) { b.frequency = (float) v; changed = true; }
		} else if (b.has_gain && b.gain_port == port) {
			const double v = clamp_to (value, b.gain_lower, b.gain_upper);
			if (std::abs (v - b.gain) > 1e-9) { b.gain = (float) v; changed = true; }
		} else if (b.has_q && b.q_port == port) {
			const double v = clamp_to (value, b.q_lower, b.q_upper);
			if (std::abs (v - b.q) > 1e-9) { b.q = (float) v; changed = true; }
		} else if (b.has_enable && b.enable_port == port) {
			const bool v = value > 0.5;
			if (v != b.enabled) { b.enabled = v; changed = true; }
		}
	}
	if (changed) { queue_draw (); }
	return changed;
}

EqView::Plot
EqView::plot () const
{
	const Gtk::Allocation a = get_allocation ();
	Plot p;
	p.x0 = 44;
	p.x1 = std::max (p.x0 + 10.0, (double) a.get_width () - 12);
	p.y0 = 12;
	p.y1 = std::max (p.y0 + 10.0, (double) a.get_height () - 30);

	double lo = 0, hi = 0;
	for (auto const& b : _bands) {
		lo = std::min (lo, (double) b.gain_lower);
		hi = std::max (hi, (double) b.gain_upper);
	}
	p.gain_min = lo < -6.0 ? std::max (-30.0, lo) : -6.0;
	p.gain_max = hi > 6.0 ? std::min (30.0, hi) : 6.0;
	if (p.gain_max - p.gain_min < 12.0) {
		const double mid = (p.gain_max + p.gain_min) / 2.0;
		p.gain_min = mid - 6.0;
		p.gain_max = mid + 6.0;
	}
	return p;
}

double
EqView::x_for_freq (double freq, Plot const& p) const
{
	const double f = clamp_to (freq, kFreqMin, kFreqMax);
	return p.x0 + (std::log (f / kFreqMin) / std::log (kFreqMax / kFreqMin)) * (p.x1 - p.x0);
}

double
EqView::y_for_gain (double gain, Plot const& p) const
{
	const double g = clamp_to (gain, p.gain_min, p.gain_max);
	return p.y0 + ((p.gain_max - g) / (p.gain_max - p.gain_min)) * (p.y1 - p.y0);
}

double
EqView::freq_at_x (double x, Plot const& p) const
{
	const double t = clamp_to ((x - p.x0) / (p.x1 - p.x0), 0.0, 1.0);
	return kFreqMin * std::pow (kFreqMax / kFreqMin, t);
}

double
EqView::gain_at_y (double y, Plot const& p) const
{
	const double t = clamp_to ((y - p.y0) / (p.y1 - p.y0), 0.0, 1.0);
	return p.gain_max - t * (p.gain_max - p.gain_min);
}

int
EqView::nearest_band (double x, double y) const
{
	const Plot p = plot ();
	int best = -1;
	double best_d = 0;
	for (int i = 0; i < (int) _bands.size (); ++i) {
		const double dx = x_for_freq (_bands[i].frequency, p) - x;
		const double dy = y_for_gain (_bands[i].gain, p) - y;
		const double d = dx * dx + dy * dy;
		if (best < 0 || d < best_d) { best = i; best_d = d; }
	}
	return best;
}

int
EqView::band_at (double x, double y, double* distance) const
{
	const int idx = nearest_band (x, y);
	if (idx < 0) {
		if (distance) { *distance = 1e18; }
		return -1;
	}
	const Plot p = plot ();
	const double dx = x_for_freq (_bands[idx].frequency, p) - x;
	const double dy = y_for_gain (_bands[idx].gain, p) - y;
	const double d = std::sqrt (dx * dx + dy * dy);
	if (distance) { *distance = d; }
	return d <= 20.0 ? idx : -1;
}

double
EqView::response_at (double freq) const
{
	double total = 0.0;
	for (auto const& b : _bands) {
		if (!b.enabled || b.frequency <= 0) { continue; }
		const double oct = std::log2 (std::max (freq, 1.0) / (double) b.frequency);
		if (b.low_shelf || b.high_shelf) {
			const double width = clamp_to (1.2 / ((double) b.q + 0.45), 0.25, 1.75);
			const double t = smoothstep ((oct / width + 1.0) / 2.0);
			total += b.low_shelf ? (double) b.gain * (1.0 - t) : (double) b.gain * t;
		} else {
			const double sigma = clamp_to (0.9 / ((double) b.q + 0.35), 0.12, 1.6);
			const double u = oct / sigma;
			total += (double) b.gain * std::exp (-0.5 * u * u);
		}
	}
	return total;
}

void
EqView::select_band (int idx)
{
	if (idx == _selected) { return; }
	_selected = idx;
	queue_draw ();
	if (idx >= 0) { _signal_band_selected.emit (idx); }
}

void
EqView::emit_band (int idx)
{
	if (idx < 0 || idx >= (int) _bands.size ()) { return; }
	queue_draw ();
	_signal_band_changed.emit (idx, _bands[idx]);
}

void
EqView::reset_band (int idx)
{
	if (idx < 0 || idx >= (int) _bands.size ()) { return; }
	fx::EqBand& b = _bands[idx];
	b.frequency = clamp_to (b.freq_normal, b.freq_lower, b.freq_upper);
	b.gain = clamp_to (b.gain_normal, b.gain_lower, b.gain_upper);
	b.q = clamp_to (b.q_normal, b.q_lower, b.q_upper);
	b.enabled = true;
	select_band (idx);
	emit_band (idx);
}

bool
EqView::on_button_press (GdkEventButton* event)
{
	if (!event || _bands.empty () || !get_sensitive ()) { return false; }
	grab_focus ();

	double dist = 0;
	int idx = band_at (event->x, event->y, &dist);
	if (idx < 0) { idx = nearest_band (event->x, event->y); }
	if (idx < 0) { return false; }
	select_band (idx);

	if (event->button == 3) {
		fx::EqBand& b = _bands[idx];
		if (b.has_enable) {
			b.enabled = !b.enabled;
			emit_band (idx);
		}
		return true;
	}
	if (event->type == GDK_2BUTTON_PRESS) {
		reset_band (idx);
		return true;
	}
	if (event->button != 1) { return false; }

	_drag_band = (dist <= 20.0) ? idx : -1;
	_last_x = event->x;
	_last_y = event->y;
	return true;
}

bool
EqView::on_button_release (GdkEventButton* event)
{
	if (!event || event->button != 1) { return false; }
	const bool was = _drag_band >= 0;
	_drag_band = -1;
	return was;
}

bool
EqView::on_motion (GdkEventMotion* event)
{
	if (!event || _drag_band < 0 || _drag_band >= (int) _bands.size () || !get_sensitive ()) {
		return false;
	}

	fx::EqBand& b = _bands[_drag_band];
	const Plot p = plot ();
	double freq = b.frequency;
	double gain = b.gain;
	if (event->state & GDK_SHIFT_MASK) {
		freq *= std::exp2 ((event->x - _last_x) / 180.0);
		gain += (double) (_last_y - event->y) * ((double) b.gain_upper - b.gain_lower) / 500.0;
	} else {
		freq = freq_at_x (event->x, p);
		gain = gain_at_y (event->y, p);
	}
	_last_x = event->x;
	_last_y = event->y;

	freq = clamp_to (freq, b.freq_lower, b.freq_upper);
	gain = clamp_to (gain, b.gain_lower, b.gain_upper);
	if (std::abs (freq - b.frequency) <= 1e-9 && std::abs (gain - b.gain) <= 1e-9) {
		return true;
	}
	b.frequency = (float) freq;
	b.gain = (float) gain;
	emit_band (_drag_band);
	return true;
}

bool
EqView::on_scroll (GdkEventScroll* event)
{
	if (!event || _bands.empty () || !get_sensitive ()) { return false; }

	double dist = 0;
	int idx = band_at (event->x, event->y, &dist);
	if (idx < 0) { idx = _selected; }
	if (idx < 0 || idx >= (int) _bands.size ()) { return false; }

	fx::EqBand& b = _bands[idx];
	if (!b.has_q) { return false; }
	select_band (idx);

	double exponent = 0.0;
	if (event->direction == GDK_SCROLL_UP) {
		exponent = 1.0;
	} else if (event->direction == GDK_SCROLL_DOWN) {
		exponent = -1.0;
	} else if (event->direction == GDK_SCROLL_RIGHT) {
		exponent = 1.0;
	} else if (event->direction == GDK_SCROLL_LEFT) {
		exponent = -1.0;
	} else if (event->delta_y != 0.0) {
		exponent = -event->delta_y;
	} else if (event->delta_x != 0.0) {
		exponent = event->delta_x;
	}
	if (exponent == 0.0) { return false; }
	if (event->state & GDK_SHIFT_MASK) { exponent *= 0.2; }

	const double q = clamp_to ((double) b.q * std::exp (exponent * 0.12), b.q_lower, b.q_upper);
	if (std::abs (q - b.q) <= 1e-9) { return true; }
	b.q = (float) q;
	emit_band (idx);
	return true;
}

bool
EqView::on_key_press (GdkEventKey* event)
{
	if (!event || _selected < 0 || _selected >= (int) _bands.size () || !get_sensitive ()) {
		return false;
	}
	fx::EqBand& b = _bands[_selected];
	const bool fine = (event->state & GDK_SHIFT_MASK) != 0;
	double freq = b.frequency;
	double gain = b.gain;
	double q = b.q;
	bool used = true;

	switch (event->keyval) {
	case GDK_KEY_Left:
		freq /= fine ? 1.005 : 1.03;
		break;
	case GDK_KEY_Right:
		freq *= fine ? 1.005 : 1.03;
		break;
	case GDK_KEY_Up:
		gain += fine ? 0.05 : 0.25;
		break;
	case GDK_KEY_Down:
		gain -= fine ? 0.05 : 0.25;
		break;
	case GDK_KEY_plus:
	case GDK_KEY_KP_Add:
	case GDK_KEY_equal:
		q *= fine ? 1.02 : 1.10;
		break;
	case GDK_KEY_minus:
	case GDK_KEY_KP_Subtract:
		q /= fine ? 1.02 : 1.10;
		break;
	case GDK_KEY_space:
		if (b.has_enable) {
			b.enabled = !b.enabled;
			emit_band (_selected);
		}
		return b.has_enable;
	case GDK_KEY_Delete:
	case GDK_KEY_BackSpace:
		reset_band (_selected);
		return true;
	default:
		used = false;
		break;
	}
	if (!used) { return false; }

	b.frequency = (float) clamp_to (freq, b.freq_lower, b.freq_upper);
	b.gain = (float) clamp_to (gain, b.gain_lower, b.gain_upper);
	b.q = (float) clamp_to (q, b.q_lower, b.q_upper);
	emit_band (_selected);
	return true;
}

bool
EqView::on_draw (Cairo::RefPtr<Cairo::Context> const& cr)
{
	const Gtk::Allocation a = get_allocation ();
	const double w = (double) a.get_width ();
	const double h = (double) a.get_height ();
	if (w < 40 || h < 30) { return true; }

	cr->set_source_rgb (0.043, 0.051, 0.071);
	cr->rectangle (0, 0, w, h);
	cr->fill ();

	cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
	cr->set_font_size (9);

	if (_bands.empty ()) {
		cr->set_source_rgb (0.55, 0.62, 0.72);
		const char* text = "Nenhuma banda de EQ detectada neste plugin";
		Cairo::TextExtents ext;
		cr->get_text_extents (text, ext);
		cr->move_to ((w - ext.width) / 2.0, h / 2.0);
		cr->show_text (text);
		return true;
	}

	const Plot p = plot ();
	const double zero_y = y_for_gain (0, p);
	const bool sensitive = get_sensitive ();

	/* Grade de frequências */
	const double freq_ticks[] = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};
	cr->set_line_width (1.0);
	for (double f : freq_ticks) {
		const double x = x_for_freq (f, p);
		cr->set_source_rgba (0.45, 0.55, 0.70, 0.16);
		cr->move_to (x, p.y0);
		cr->line_to (x, p.y1);
		cr->stroke();
		char buf[16];
		if (f >= 1000) {
			std::snprintf (buf, sizeof (buf), "%.0fk", f / 1000.0);
		} else {
			std::snprintf (buf, sizeof (buf), "%.0f", f);
		}
		Cairo::TextExtents ext;
		cr->get_text_extents (buf, ext);
		cr->set_source_rgba (0.62, 0.70, 0.82, 0.85);
		cr->move_to (x - ext.width / 2.0, p.y1 + 14);
		cr->show_text (buf);
	}

	/* Grade de ganhos */
	for (double g = -24; g <= 24.01; g += 6.0) {
		if (g < p.gain_min || g > p.gain_max) { continue; }
		const double y = y_for_gain (g, p);
		const bool is_zero = std::abs (g) < 1e-9;
		cr->set_source_rgba (0.45, 0.55, 0.70, is_zero ? 0.38 : 0.16);
		cr->set_line_width (is_zero ? 1.2 : 1.0);
		cr->move_to (p.x0, y);
		cr->line_to (p.x1, y);
		cr->stroke();
		char buf[20];
		std::snprintf (buf, sizeof (buf), "%+.0f", g);
		Cairo::TextExtents ext;
		cr->get_text_extents (buf, ext);
		cr->set_source_rgba (0.62, 0.70, 0.82, 0.85);
		cr->move_to (p.x0 - 5 - ext.width, y + 3);
		cr->show_text (buf);
	}

	/* Curva de resposta aproximada a partir das bandas reais */
	const int samples = 180;
	cr->begin_new_path ();
	for (int i = 0; i <= samples; ++i) {
		const double t = (double) i / (double) samples;
		const double f = kFreqMin * std::pow (kFreqMax / kFreqMin, t);
		const double x = p.x0 + t * (p.x1 - p.x0);
		const double y = y_for_gain (response_at (f), p);
		if (i == 0) { cr->move_to (x, y); } else { cr->line_to (x, y); }
	}
	if (sensitive) {
		cr->save ();
		cr->line_to (p.x1, zero_y);
		cr->line_to (p.x0, zero_y);
		cr->close_path ();
		cr->set_source_rgba (0.20, 0.88, 0.88, 0.10);
		cr->fill ();
		cr->restore ();
		/* Redesenha o traço (o fill caminho acima consumiu o path). */
		cr->begin_new_path ();
		for (int i = 0; i <= samples; ++i) {
			const double t = (double) i / (double) samples;
			const double f = kFreqMin * std::pow (kFreqMax / kFreqMin, t);
			const double x = p.x0 + t * (p.x1 - p.x0);
			const double y = y_for_gain (response_at (f), p);
			if (i == 0) { cr->move_to (x, y); } else { cr->line_to (x, y); }
		}
		cr->set_source_rgba (0.20, 0.88, 0.88, 0.95);
	} else {
		cr->set_source_rgba (0.45, 0.50, 0.58, 0.75);
	}
	cr->set_line_width (2.2);
	cr->set_line_cap (Cairo::LINE_CAP_ROUND);
	cr->stroke ();

	/* Moldura */
	cr->set_source_rgba (0.35, 0.43, 0.56, 0.65);
	cr->set_line_width (1.0);
	cr->rectangle (p.x0, p.y0, p.x1 - p.x0, p.y1 - p.y0);
	cr->stroke ();

	/* Pontos das bandas */
	for (int i = 0; i < (int) _bands.size (); ++i) {
		const fx::EqBand& b = _bands[i];
		const Rgb c = kPalette[i % (sizeof (kPalette) / sizeof (kPalette[0]))];
		const double x = x_for_freq (b.frequency, p);
		const double y = y_for_gain (b.gain, p);
		const double radius = (i == _selected) ? 8.0 : 6.0;

		if (i == _selected) {
			cr->set_source_rgba (1, 1, 1, 0.9);
			cr->arc (x, y, radius + 2.5, 0, 2 * G_PI);
			cr->stroke ();
		}
		cr->arc (x, y, radius, 0, 2 * G_PI);
		if (b.enabled && sensitive) {
			cr->set_source_rgb (c.r, c.g, c.b);
		} else {
			cr->set_source_rgb (0.16, 0.19, 0.24);
		}
		cr->fill_preserve ();
		cr->set_source_rgb (b.enabled ? 0.95 : 0.45, b.enabled ? 0.97 : 0.48, b.enabled ? 1.0 : 0.52);
		cr->set_line_width (1.2);
		cr->stroke ();

		char num[8];
		std::snprintf (num, sizeof (num), "%d", i + 1);
		Cairo::TextExtents ext;
		cr->get_text_extents (num, ext);
		cr->set_source_rgb (b.enabled ? 0.05 : 0.65, b.enabled ? 0.08 : 0.68, b.enabled ? 0.10 : 0.72);
		cr->move_to (x - ext.width / 2.0, y + ext.height / 2.0);
		cr->show_text (num);
	}

	/* Readout da banda selecionada */
	if (_selected >= 0 && _selected < (int) _bands.size ()) {
		const fx::EqBand& b = _bands[_selected];
		char buf[128];
		if (b.has_q) {
			std::snprintf (buf, sizeof (buf), "%s · %s · %+.1f dB · Q %.2f%s",
			               b.label.c_str (), format_freq (b.frequency).c_str (),
			               (double) b.gain, (double) b.q, b.enabled ? "" : " (off)");
		} else {
			std::snprintf (buf, sizeof (buf), "%s · %s · %+.1f dB%s",
			               b.label.c_str (), format_freq (b.frequency).c_str (),
			               (double) b.gain, b.enabled ? "" : " (off)");
		}
		cr->set_font_size (10);
		cr->set_source_rgba (0.88, 0.92, 1.0, 0.92);
		cr->move_to (p.x0 + 8, p.y0 + 14);
		cr->show_text (buf);
		cr->set_font_size (9);
	}

	if (has_focus ()) {
		cr->set_dash (std::vector<double>{4.0, 3.0}, 0.0);
		cr->set_source_rgba (0.9, 0.93, 1.0, 0.55);
		cr->set_line_width (1.0);
		cr->rectangle (p.x0 - 3, p.y0 - 3, (p.x1 - p.x0) + 6, (p.y1 - p.y0) + 6);
		cr->stroke ();
		cr->unset_dash ();
	}

	return true;
}

} // namespace spook
