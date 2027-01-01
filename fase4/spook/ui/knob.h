/* SPECTER: knob rotativo desenhado com Cairo (GTK3 não traz um pronto). */
#pragma once

#include <gdkmm/rgba.h>
#include <gtkmm/drawingarea.h>
#include <sigc++/signal.h>

namespace spook {

class Knob : public Gtk::DrawingArea {
  public:
	Knob (double lower, double upper, double value, double default_value,
	      bool logarithmic = false, bool integer = false, bool bipolar = false);
	~Knob () override;

	void configure (double lower, double upper, double value, double default_value,
	                bool logarithmic = false, bool integer = false, bool bipolar = false);
	void set_accent_color (Gdk::RGBA const& color);
	void set_bipolar (bool bipolar);

	void set_value (double value, bool emit_changed = false);
	double get_value () const { return _value; }
	double get_default_value () const { return _default_value; }
	void reset_to_default ();

	sigc::signal<void (double)>& signal_value_changed () { return _signal_value_changed; }

  protected:
	bool on_draw (Cairo::RefPtr<Cairo::Context> const& cr) override;

  private:
	bool on_button_press (GdkEventButton* event);
	bool on_button_release (GdkEventButton* event);
	bool on_motion (GdkEventMotion* event);
	bool on_scroll (GdkEventScroll* event);
	bool on_key_press (GdkEventKey* event);

	double normalized_from_value (double value) const;
	double value_from_normalized (double normalized) const;
	void set_normalized (double normalized);
	void draw_arc (Cairo::RefPtr<Cairo::Context> const& cr, double cx, double cy,
	               double radius, double normalized) const;
	bool edit_value_dialog ();

	double _lower = 0.0;
	double _upper = 1.0;
	double _value = 0.0;
	double _default_value = 0.0;
	bool _logarithmic = false;
	bool _integer = false;
	bool _bipolar = false;
	bool _dragging = false;
	bool _hover = false;
	double _last_drag_y = 0.0;
	Gdk::RGBA _accent;
	sigc::signal<void (double)> _signal_value_changed;
};

} // namespace spook
