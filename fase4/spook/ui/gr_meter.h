/* SPECTER: medidor de redução de ganho (somente leitura). */
#pragma once

#include <gtkmm.h>

namespace spook {

class GainReductionMeter : public Gtk::DrawingArea {
  public:
	GainReductionMeter ();
	~GainReductionMeter () override;

	void set_reading (double gr_db, bool available);

  protected:
	bool on_draw (Cairo::RefPtr<Cairo::Context> const& cr) override;

  private:
	double _gr_db = 0.0;
	double _peak_db = 0.0;
	bool _available = false;
};

} // namespace spook
