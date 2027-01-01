/* SPECTER: medidor de redução de ganho (somente leitura). */
#include "ui/gr_meter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace spook {

GainReductionMeter::GainReductionMeter ()
{
	set_size_request (190, 46);
	set_tooltip_text ("redução de ganho do plugin selecionado (somente leitura)");
}

GainReductionMeter::~GainReductionMeter () = default;

void
GainReductionMeter::set_reading (double gr_db, bool available)
{
	_available = available;
	_gr_db = available ? std::max (-30.0, std::min (0.0, gr_db)) : 0.0;
	_peak_db = std::min (_peak_db - 0.3, _gr_db);
	if (_gr_db < _peak_db) { _peak_db = _gr_db; }
	if (_peak_db < -30.0) { _peak_db = -30.0; }
	queue_draw ();
}

bool
GainReductionMeter::on_draw (Cairo::RefPtr<Cairo::Context> const& cr)
{
	const Gtk::Allocation a = get_allocation ();
	const double w = (double) a.get_width ();
	const double h = (double) a.get_height ();
	if (w < 40 || h < 20) { return true; }

	const double x0 = 8;
	const double x1 = w - 8;
	const double y = 8;
	const double bh = 10;
	const double scale = 24.0;

	cr->set_source_rgb (0.043, 0.051, 0.071);
	cr->rectangle (0, 0, w, h);
	cr->fill ();
	cr->set_source_rgba (0.35, 0.43, 0.56, 0.65);
	cr->set_line_width (1.0);
	cr->rectangle (0.5, 0.5, w - 1, h - 1);
	cr->stroke ();

	cr->set_source_rgba (1, 1, 1, 0.08);
	cr->rectangle (x0, y, x1 - x0, bh);
	cr->fill ();

	if (_available) {
		const double frac = std::min (1.0, std::abs (_gr_db) / scale);
		const double bw = frac * (x1 - x0);
		cr->set_source_rgb (1.0, 0.62, 0.05);
		cr->rectangle (x1 - bw, y, bw, bh);
		cr->fill ();

		const double peak_frac = std::min (1.0, std::abs (_peak_db) / scale);
		const double peak_x = x1 - peak_frac * (x1 - x0);
		cr->set_source_rgb (1.0, 0.95, 0.75);
		cr->rectangle (peak_x - 1, y - 2, 2, bh + 4);
		cr->fill ();
	}

	cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
	cr->set_font_size (9);
	cr->set_source_rgba (0.62, 0.70, 0.82, 0.9);
	cr->move_to (x0, y + bh + 11);
	cr->show_text ("-20");
	Cairo::TextExtents ext;
	cr->get_text_extents ("0", ext);
	cr->move_to (x1 - ext.width, y + bh + 11);
	cr->show_text ("0");

	char buf[48];
	if (_available) {
		std::snprintf (buf, sizeof (buf), "GR %+.1f dB", _gr_db);
	} else {
		std::snprintf (buf, sizeof (buf), "GR — sem leitura");
	}
	cr->get_text_extents (buf, ext);
	cr->set_source_rgba (0.88, 0.92, 1.0, 0.95);
	cr->move_to ((w - ext.width) / 2.0, h - 3);
	cr->show_text (buf);
	return true;
}

} // namespace spook
