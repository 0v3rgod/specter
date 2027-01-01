/* SPECTER: curva de EQ interativa ligada aos parâmetros reais do plugin. */
#pragma once

#include <gtkmm.h>
#include <sigc++/signal.h>
#include <vector>

#include "core/fx.h"

namespace spook {

class EqView : public Gtk::DrawingArea {
  public:
	EqView ();
	~EqView () override;

	void set_bands (std::vector<fx::EqBand> const& bands);
	std::vector<fx::EqBand> const& bands () const { return _bands; }
	int selected_band () const { return _selected; }

	/* Atualiza um campo a partir de um knob/checkbox sem emitir sinal. */
	bool update_band_from_param (unsigned port, double value);

	sigc::signal<void (int, fx::EqBand const&)>& signal_band_changed ()
	{
		return _signal_band_changed;
	}
	sigc::signal<void (int)>& signal_band_selected ()
	{
		return _signal_band_selected;
	}

  protected:
	bool on_draw (Cairo::RefPtr<Cairo::Context> const& cr) override;

  private:
	struct Plot {
		double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
		double gain_min = -18, gain_max = 18;
	};

	bool on_button_press (GdkEventButton* event);
	bool on_button_release (GdkEventButton* event);
	bool on_motion (GdkEventMotion* event);
	bool on_scroll (GdkEventScroll* event);
	bool on_key_press (GdkEventKey* event);

	Plot plot () const;
	double x_for_freq (double freq, Plot const& p) const;
	double y_for_gain (double gain, Plot const& p) const;
	double freq_at_x (double x, Plot const& p) const;
	double gain_at_y (double y, Plot const& p) const;
	int band_at (double x, double y, double* distance = nullptr) const;
	int nearest_band (double x, double y) const;
	double response_at (double freq) const;
	void select_band (int idx);
	void emit_band (int idx);
	void reset_band (int idx);
	static double clamp_to (double v, double lo, double hi);

	std::vector<fx::EqBand> _bands;
	int _selected = -1;
	int _drag_band = -1;
	double _last_x = 0, _last_y = 0;
	sigc::signal<void (int, fx::EqBand const&)> _signal_band_changed;
	sigc::signal<void (int)> _signal_band_selected;
};

} // namespace spook
