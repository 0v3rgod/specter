/* SPECTER: knob rotativo desenhado com Cairo (GTK3 não traz um pronto). */
#include "ui/knob.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

#include <gdk/gdkkeysyms.h>
#include <gtkmm/dialog.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>

namespace spook {

namespace {

constexpr double kStartAngle = 3.0 * G_PI / 4.0;   /* sudoeste (-135°) */
constexpr double kSweepAngle = 3.0 * G_PI / 2.0;   /* 270° até sudeste */

double clamp01 (double v)
{
	return std::max (0.0, std::min (1.0, v));
}

} // namespace

Knob::Knob (double lower, double upper, double value, double default_value,
            bool logarithmic, bool integer, bool bipolar)
{
	_accent.set_rgba (0.2, 0.88, 0.88, 1.0);
	set_can_focus (true);
	set_size_request (72, 72);
	set_tooltip_text ("arrastar na vertical · Shift = ajuste fino · "
	                  "duplo clique = valor padrão · roda do mouse = ajuste fino · "
	                  "Ctrl+clique ou botão direito = digitar valor");
	add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK |
	            Gdk::BUTTON1_MOTION_MASK | Gdk::POINTER_MOTION_MASK |
	            Gdk::SCROLL_MASK | Gdk::SMOOTH_SCROLL_MASK);

	signal_button_press_event ().connect (sigc::mem_fun (*this, &Knob::on_button_press));
	signal_button_release_event ().connect (sigc::mem_fun (*this, &Knob::on_button_release));
	signal_motion_notify_event ().connect (sigc::mem_fun (*this, &Knob::on_motion));
	signal_scroll_event ().connect (sigc::mem_fun (*this, &Knob::on_scroll));
	signal_key_press_event ().connect (sigc::mem_fun (*this, &Knob::on_key_press));
	signal_enter_notify_event ().connect ([this] (GdkEventCrossing*) {
		_hover = true;
		queue_draw ();
		return false;
	});
	signal_leave_notify_event ().connect ([this] (GdkEventCrossing*) {
		_hover = false;
		queue_draw ();
		return false;
	});
	signal_focus_in_event ().connect ([this] (GdkEventFocus*) {
		queue_draw ();
		return false;
	});
	signal_focus_out_event ().connect ([this] (GdkEventFocus*) {
		queue_draw ();
		return false;
	});

	configure (lower, upper, value, default_value, logarithmic, integer, bipolar);
}

Knob::~Knob () = default;

void
Knob::configure (double lower, double upper, double value, double default_value,
                 bool logarithmic, bool integer, bool bipolar)
{
	_lower = lower;
	_upper = upper;
	if (!(_upper > _lower)) { _upper = _lower + 1.0; }
	_logarithmic = logarithmic && _lower > 0.0 && _upper > _lower;
	_integer = integer;
	_bipolar = bipolar;
	_default_value = value_from_normalized (normalized_from_value (default_value));
	_value = value_from_normalized (normalized_from_value (value));
	queue_draw ();
}

void
Knob::set_bipolar (bool bipolar)
{
	_bipolar = bipolar;
	queue_draw ();
}

void
Knob::set_accent_color (Gdk::RGBA const& color)
{
	_accent = color;
	queue_draw ();
}

double
Knob::normalized_from_value (double value) const
{
	const double v = std::max (_lower, std::min (_upper, value));
	if (_logarithmic) {
		return clamp01 (std::log (v / _lower) / std::log (_upper / _lower));
	}
	return clamp01 ((v - _lower) / (_upper - _lower));
}

double
Knob::value_from_normalized (double normalized) const
{
	const double n = clamp01 (normalized);
	double v;
	if (_logarithmic) {
		v = _lower * std::pow (_upper / _lower, n);
	} else {
		v = _lower + n * (_upper - _lower);
	}
	if (_integer) { v = std::round (v); }
	return std::max (_lower, std::min (_upper, v));
}

void
Knob::set_value (double value, bool emit_changed)
{
	const double v = value_from_normalized (normalized_from_value (value));
	if (std::abs (v - _value) <= 1e-12) { return; }
	_value = v;
	queue_draw ();
	if (emit_changed) { _signal_value_changed.emit (_value); }
}

void
Knob::set_normalized (double normalized)
{
	const double v = value_from_normalized (normalized);
	if (std::abs (v - _value) <= 1e-12) { return; }
	_value = v;
	queue_draw ();
	_signal_value_changed.emit (_value);
}

void
Knob::reset_to_default ()
{
	set_value (_default_value, true);
}

bool
Knob::edit_value_dialog ()
{
	Gtk::Window* top = dynamic_cast<Gtk::Window*> (get_toplevel ());
	Gtk::Dialog* dptr = top ? new Gtk::Dialog ("Valor exato", *top, true)
	                        : new Gtk::Dialog ("Valor exato", true);
	Gtk::Dialog& d = *dptr;
	if (top) { d.set_transient_for (*top); }
	d.set_modal (true);
	d.set_border_width (10);

	Gtk::Label hint ("Digite o valor no intervalo permitido e aperte Enter.");
	Gtk::Entry entry;
	{
		std::ostringstream ss;
		ss.setf (std::ios::fixed);
		ss.precision (_integer ? 0 : 3);
		ss << _value;
		entry.set_text (ss.str ());
	}
	entry.select_region (0, -1);
	d.get_content_area ()->pack_start (hint, false, false, 4);
	d.get_content_area ()->pack_start (entry, false, false, 4);
	d.add_button ("Cancelar", Gtk::RESPONSE_CANCEL);
	d.add_button ("OK", Gtk::RESPONSE_OK);
	entry.signal_activate ().connect ([&d] () { d.response (Gtk::RESPONSE_OK); });
	d.show_all_children ();

	bool ok = false;
	if (d.run () == Gtk::RESPONSE_OK) {
		std::string text = entry.get_text ();
		for (char& c : text) {
			if (c == ',') { c = '.'; }
		}
		char* end = nullptr;
		const double v = std::strtod (text.c_str (), &end);
		if (end != text.c_str ()) {
			set_value (v, true);
			ok = true;
		}
	}
	delete dptr;
	return ok;
}

bool
Knob::on_button_press (GdkEventButton* event)
{
	if (!event || !get_sensitive ()) { return false; }

	if (event->button == 3 || (event->button == 1 && (event->state & GDK_CONTROL_MASK))) {
		grab_focus ();
		edit_value_dialog ();
		return true;
	}
	if (event->button != 1) { return false; }

	grab_focus ();
	if (event->type == GDK_2BUTTON_PRESS) {
		_dragging = false;
		reset_to_default ();
		return true;
	}

	_dragging = true;
	_last_drag_y = event->y;
	return true;
}

bool
Knob::on_button_release (GdkEventButton* event)
{
	if (!event || event->button != 1) { return false; }
	const bool was_dragging = _dragging;
	_dragging = false;
	return was_dragging;
}

bool
Knob::on_motion (GdkEventMotion* event)
{
	if (!event || !_dragging || !get_sensitive ()) { return false; }

	const double pixels = (event->state & GDK_SHIFT_MASK) ? 800.0 : 160.0;
	const double delta = (_last_drag_y - event->y) / pixels;
	_last_drag_y = event->y;
	if (delta != 0.0) {
		set_normalized (normalized_from_value (_value) + delta);
	}
	return true;
}

bool
Knob::on_scroll (GdkEventScroll* event)
{
	if (!event || !get_sensitive ()) { return false; }

	const double step = (event->state & GDK_SHIFT_MASK) ? 0.004 : 0.04;
	double delta = 0.0;
	if (event->direction == GDK_SCROLL_UP) {
		delta = step;
	} else if (event->direction == GDK_SCROLL_DOWN) {
		delta = -step;
	} else if (event->direction == GDK_SCROLL_LEFT) {
		delta = -step;
	} else if (event->direction == GDK_SCROLL_RIGHT) {
		delta = step;
	} else if (event->delta_y != 0.0) {
		delta = -event->delta_y * step;
	} else if (event->delta_x != 0.0) {
		delta = event->delta_x * step;
	}

	if (delta == 0.0) { return false; }
	set_normalized (normalized_from_value (_value) + delta);
	return true;
}

bool
Knob::on_key_press (GdkEventKey* event)
{
	if (!event || !get_sensitive ()) { return false; }

	const bool fine = (event->state & GDK_SHIFT_MASK) != 0;
	const double step = fine ? 0.001 : 0.01;
	const double normalized = normalized_from_value (_value);

	switch (event->keyval) {
	case GDK_KEY_Up:
	case GDK_KEY_Right:
		set_normalized (normalized + step);
		return true;
	case GDK_KEY_Down:
	case GDK_KEY_Left:
		set_normalized (normalized - step);
		return true;
	case GDK_KEY_Page_Up:
		set_normalized (normalized + 0.1);
		return true;
	case GDK_KEY_Page_Down:
		set_normalized (normalized - 0.1);
		return true;
	case GDK_KEY_Home:
		set_normalized (0.0);
		return true;
	case GDK_KEY_End:
		set_normalized (1.0);
		return true;
	case GDK_KEY_Return:
	case GDK_KEY_KP_Enter:
	case GDK_KEY_space:
	case GDK_KEY_Delete:
	case GDK_KEY_BackSpace:
		reset_to_default ();
		return true;
	default:
		return false;
	}
}

void
Knob::draw_arc (Cairo::RefPtr<Cairo::Context> const& cr, double cx, double cy,
                double radius, double normalized) const
{
	double from = 0.0;
	double to = normalized;
	if (_bipolar) {
		/* Arco parte do padrão/centro para o valor atual (pan, ganho de EQ). */
		const double center = normalized_from_value (_default_value);
		from = std::min (center, normalized);
		to = std::max (center, normalized);
	}
	if (to <= from) { return; }
	cr->set_line_cap (Cairo::LINE_CAP_ROUND);
	cr->arc (cx, cy, radius, kStartAngle + kSweepAngle * from,
	         kStartAngle + kSweepAngle * to);
	cr->stroke ();
}

bool
Knob::on_draw (Cairo::RefPtr<Cairo::Context> const& cr)
{
	const Gtk::Allocation allocation = get_allocation ();
	const double w = (double) allocation.get_width ();
	const double h = (double) allocation.get_height ();
	if (w < 8.0 || h < 8.0) { return true; }

	const double cx = w / 2.0;
	const double cy = h / 2.0;
	const double outer_radius = std::min (w, h) / 2.0 - 5.0;
	const double track_radius = outer_radius;
	const double body_radius = outer_radius * 0.68;
	const double normalized = normalized_from_value (_value);
	const bool sensitive = get_sensitive ();

	/* Trilha */
	cr->set_line_width (std::max (4.0, outer_radius * 0.18));
	cr->set_source_rgb (0.14, 0.18, 0.24);
	cr->arc (cx, cy, track_radius, kStartAngle, kStartAngle + kSweepAngle);
	cr->stroke ();

	/* Arco do valor */
	if (sensitive) {
		cr->set_source_rgba (_accent.get_red (), _accent.get_green (), _accent.get_blue (), _accent.get_alpha ());
	} else {
		cr->set_source_rgba (0.35, 0.38, 0.42, 0.55);
	}
	draw_arc (cr, cx, cy, track_radius, normalized);

	/* Corpo do knob */
	auto body = Cairo::RadialGradient::create (cx - body_radius * 0.25, cy - body_radius * 0.3,
	                                           body_radius * 0.1, cx, cy, body_radius);
	if (sensitive && (_hover || has_focus ())) {
		body->add_color_stop_rgb (0.0, 0.16, 0.19, 0.24);
		body->add_color_stop_rgb (1.0, 0.07, 0.09, 0.12);
	} else if (sensitive) {
		body->add_color_stop_rgb (0.0, 0.13, 0.16, 0.20);
		body->add_color_stop_rgb (1.0, 0.06, 0.07, 0.10);
	} else {
		body->add_color_stop_rgb (0.0, 0.10, 0.10, 0.11);
		body->add_color_stop_rgb (1.0, 0.05, 0.05, 0.06);
	}
	cr->arc (cx, cy, body_radius, 0.0, 2.0 * G_PI);
	cr->set_source (body);
	cr->fill_preserve ();
	cr->set_source_rgb (0.23, 0.28, 0.36);
	cr->set_line_width (1.0);
	cr->stroke ();

	/* Ponteiro */
	const double angle = kStartAngle + kSweepAngle * normalized;
	cr->set_line_cap (Cairo::LINE_CAP_ROUND);
	cr->set_line_width (std::max (2.0, body_radius * 0.09));
	cr->set_source_rgb (sensitive ? 0.92 : 0.45, sensitive ? 0.95 : 0.46, sensitive ? 1.0 : 0.48);
	cr->move_to (cx + std::cos (angle) * body_radius * 0.18,
	             cy + std::sin (angle) * body_radius * 0.18);
	cr->line_to (cx + std::cos (angle) * body_radius * 0.58,
	             cy + std::sin (angle) * body_radius * 0.58);
	cr->stroke ();

	/* Anel indicando foco de teclado */
	if (has_focus ()) {
		cr->set_dash (std::vector<double>{3.0, 3.0}, 0.0);
		cr->set_line_width (1.0);
		cr->set_source_rgba (0.9, 0.93, 1.0, 0.65);
		cr->arc (cx, cy, outer_radius + 2.0, 0.0, 2.0 * G_PI);
		cr->stroke ();
		cr->unset_dash ();
	}

	return true;
}

} // namespace spook
