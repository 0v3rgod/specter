/* SPECTER: medidor LUFS/True Peak/RMS */ 
#include "ui/meter.h"
#include <cairomm/cairomm.h>
#include <algorithm>

namespace spook {

MeterView::MeterView()
{
    set_size_request(300, 120);
    signal_draw().connect(sigc::mem_fun(*this, &MeterView::on_draw));
}

MeterView::~MeterView()
{}

void MeterView::update_readings(const MeterReading& r)
{
    _reading = r;
    queue_draw();
}

bool MeterView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr)
{
    int w = get_width();
    int h = get_height();

    /* Fundo escuro */
    cr->set_source_rgb(0.1, 0.1, 0.1);
    cr->paint();

    double mx = _margin;
    double my = _margin;
    double bw = w - 2.0 * _margin;
    double bh = h - 2.0 * _margin;

    /* Desenhar LUFS (esquerda) */
    cr->set_source_rgb(0.0, 0.8, 0.8); /* Ciano */
    double lufs_y = my + bh - (_reading.lufs + 60.0) / 60.0 * bh;
    cr->move_to(mx, lufs_y);
    cr->line_to(mx + bw/3.0, lufs_y);
    cr->line_to(mx + bw/3.0, my + bh);
    cr->line_to(mx, my + bh);
    cr->close_path();
    cr->fill();

    /* Desenhar True Peak (centro) */
    cr->set_source_rgb(1.0, 0.5, 0.0); /* Laranja */
    double tp_y = my + bh - (_reading.true_peak + 6.0) / 6.0 * bh;
    cr->move_to(mx + bw/3.0, tp_y);
    cr->line_to(mx + 2.0*bw/3.0, tp_y);
    cr->line_to(mx + 2.0*bw/3.0, my + bh);
    cr->line_to(mx + bw/3.0, my + bh);
    cr->close_path();
    cr->fill();

    /* Desenhar RMS (direita) */
    cr->set_source_rgb(1.0, 0.8, 0.0); /* Amarelo */
    double rms_y = my + bh - (_reading.rms + 60.0) / 60.0 * bh;
    cr->move_to(mx + 2.0*bw/3.0, rms_y);
    cr->line_to(mx + bw, rms_y);
    cr->line_to(mx + bw, my + bh);
    cr->line_to(mx + 2.0*bw/3.0, my + bh);
    cr->close_path();
    cr->fill();

    /* Rótulos */
    cr->set_source_rgb(0.9, 0.9, 0.9);
    cr->select_font_face("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_BOLD);
    cr->set_font_size(10);

    cr->move_to(mx + bw/6.0 - 15, my + bh + 20);
    cr->show_text("LUFS");

    cr->move_to(mx + bw/2.0 - 15, my + bh + 20);
    cr->show_text("TP");

    cr->move_to(mx + 5.0*bw/6.0 - 15, my + bh + 20);
    cr->show_text("RMS");

    /* Valores */
    cr->set_font_size(12);
    cr->move_to(mx + bw/6.0 - 25, my - 5);
    cr->show_text(Glib::ustring::format((int)_reading.lufs, " LU").c_str());

    cr->move_to(mx + bw/2.0 - 25, my - 5);
    cr->show_text(Glib::ustring::format((int)_reading.true_peak, " dB").c_str());

    cr->move_to(mx + 5.0*bw/6.0 - 25, my - 5);
    cr->show_text(Glib::ustring::format((int)_reading.rms, " dB").c_str());

    /* Linhas de referência */
    cr->set_source_rgb(0.4, 0.4, 0.4);
    cr->set_line_width(1.0);
    cr->move_to(mx, my + bh/2.0);
    cr->line_to(mx + bw, my + bh/2.0);
    cr->stroke();

    return true;
}

} // namespace spook