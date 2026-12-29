/* SPECTER: equalizador grafico Cairo */
#include "ui/eq_view.h"

#include <cairomm/cairomm.h>
#include <algorithm>

namespace spook {

EqView::EqView ()
{
	set_size_request (200, 150);
	signal_draw ().connect (sigc::mem_fun (*this, &EqView::on_draw));
}

EqView::~EqView ()
{}

void
EqView::set_bands (const std::vector<EqBand>& bands)
{
	_bands = bands;
	queue_draw ();
}

bool
EqView::on_draw (const Cairo::RefPtr<Cairo::Context>& cr)
{
	if (_bands.empty ()) {
		/* Desenhar fundo vazio com texto */
		cr->set_source_rgb (0.1, 0.1, 0.1);
		cr->paint ();

		cr->set_source_rgb (0.6, 0.6, 0.6);
		cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
		cr->set_font_size (12);
		cr->move_to (_margin, _height / 2.0);
		cr->show_text ("Nenhuma banda");
		return true;
	}

	int w = _width;
	int h = _height;
	double mx = _margin;
	double my = _margin;
	double bw = w - 2.0 * mx;
	double bh = h - 2.0 * my;

	/* Fundo */
	cr->set_source_rgb (0.1, 0.1, 0.1);
	cr->paint ();

	/* Eixos */
	cr->set_source_rgb (0.5, 0.5, 0.5);
	cr->move_to (mx, my);
	cr->line_to (mx + bw, my);
	cr->line_to (mx + bw, my + bh);
	cr->line_to (mx, my + bh);
	cr->stroke ();

	/* Eixo X (frequencia) - escala log */
	cr->set_source_rgb (0.7, 0.7, 0.7);
	cr->set_line_width (1.0);
	double fx_min = 20.0;
	double fx_max = 20000.0;
	double steps = 4; /* 5 marcas */
	for (int i = 0; i <= steps; ++i) {
		double x = mx + (bw / steps) * i;
		cr->move_to (x, my);
		cr->line_to (x, my + 8.0);
		cr->stroke ();
		double val = fx_min * std::pow (fx_max / fx_min, i / (double) steps);
		cr->move_to (x - 15, my + bh + 4);
		cr->show_text (Glib::ustring::format ((int)val).c_str ());
	}

	/* Eixo Y (ganho) */
	for (int i = 0; i <= steps; ++i) {
		double y = my + bh - (bh / steps) * i;
		cr->move_to (mx - 8, y);
		cr->line_to (mx, y);
		cr->stroke ();
		cr->move_to (mx - 20, y + 2);
		cr->show_text (Glib::ustring::format ((int)(-20.0 + 40.0 * i / steps)).append (" dB").c_str ());
	}

	/* Desenhar bandas */
	if (_bands.size () > 0) {
		/* Encontrar max gain para normalizacao */
		float max_gain = 0.0f;
		for (auto const& b : _bands) {
			max_gain = std::max (max_gain, std::fabs (b.gain));
		}
		if (max_gain == 0.0f) max_gain = 1.0f;

		/* Desenhar cada banda */
		for (size_t i = 0; i < _bands.size (); ++i) {
			const EqBand& b = _bands[i];

			/* Frequencia em escala log */
			double x = mx + (bw / std::log10 (fx_max / fx_min)) * std::log10 (b.frequency / fx_min);

			/* Altura baseada no gain */
			double h_norm = bh * (std::max (0.0, std::min (1.0, (b.gain + max_gain) / (2.0 * max_gain))));
			double y = my + bh - h_norm;

			/* Largura da banda proporcional a Q */
			double qw = std::max (2.0, 20.0 / (b.q + 0.1));
			qw = std::min (qw, bw / 4.0);

			/* Cor: verde se ativo, cinza se desativado */
			double r = b.enabled ? 0.3 : 0.5;
			double g = b.enabled ? 0.8 : 0.5;
			double bl = b.enabled ? 0.3 : 0.5;
			cr->set_source_rgb (r, g, bl);

			/* Desenhar retangulo da banda */
			cr->rectangle (x - qw/2.0, my, qw, my + bh);
			cr->fill ();

			/* Desenhar contorno */
			cr->set_source_rgb (0.0, 0.0, 0.0);
			cr->set_line_width (1.0);
			cr->rectangle (x - qw/2.0, my, qw, my + bh);
			cr->stroke ();

			/* Rotulo */
			cr->set_source_rgb (1.0, 1.0, 1.0);
			cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_BOLD);
			cr->set_font_size (8.0);
			cr->move_to (x - qw/2.0, my + bh + 14);
			cr->show_text (b.label.c_str ());
		}
	}

	return true;
}

} // namespace spook
