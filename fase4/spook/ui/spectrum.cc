/* SPECTER: analisador de espectro FFT */ 
#include "ui/spectrum.h"
#include <cmath>
#include <algorithm>
#include <numeric>

namespace spook {

SpectrumView::SpectrumView()
{
    set_size_request(SPECTRUM_WIDTH, SPECTRUM_HEIGHT);
    signal_draw().connect(sigc::mem_fun(*this, &SpectrumView::on_draw));
    _magnitude_db.resize(NUM_BINS, 0.0f);
}

SpectrumView::~SpectrumView()
{}

void SpectrumView::update_fft(const std::vector<float>& pcm_data, int nframes)
{
    if (pcm_data.size() < FFT_SIZE) {
        /* Preencher com zeros se dados insuficientes */
        std::fill(_magnitude_db.begin(), _magnitude_db.end(), 0.0f);
        queue_draw();
        return;
    }

    /* Aplicar janela Hann e calcular FFT */
    std::vector<std::complex<float>> fft_input(FFT_SIZE);
    for (int i = 0; i < FFT_SIZE; ++i) {
        float window = 0.5f * (1.0f - cos(2.0f * M_PI * i / (FFT_SIZE - 1)));
        fft_input[i] = std::complex<float>(pcm_data[i] * window, 0.0f);
    }

    /* FFT simples (Cooley-Tukey iterativo) */
    std::vector<std::complex<float>> x = fft_input;
    for (int len = 2; len <= FFT_SIZE; len *= 2) {
        for (int i = 0; i < FFT_SIZE; i += len) {
            for (int j = 0; j < len/2; ++j) {
                std::complex<float> u = x[i+j];
                std::complex<float> v = x[i+j+len/2] * std::complex<float>(cos(M_PI*j/(len/2)), -sin(M_PI*j/(len/2)));
                x[i+j] = u + v;
                x[i+j+len/2] = u - v;
            }
        }
    }

    /* Calcular magnitude em dB */
    for (int i = 0; i < NUM_BINS; ++i) {
        float magnitude = std::abs(x[i]);
        /* Converter para dB com floor -120dB */
        float db = 20.0f * std::log10(std::max(magnitude, 1e-6f));
        if (db < -120.0f) db = -120.0f;
        _magnitude_db[i] = db;
    }

    queue_draw();
}

bool SpectrumView::on_draw(const Cairo::RefPtr<Cairo::Context>& cr)
{
    int w = get_width();
    int h = get_height();

    /* Fundo preto */
    cr->set_source_rgb(0.0, 0.0, 0.0);
    cr->paint();

    if (_magnitude_db.empty()) return true;

    double mx = _margin_left;
    double my = _margin_top;
    double bw = w - _margin_left - _margin_right;
    double bh = h - _margin_top - _margin_bottom;

    /* Eixo X - frequencia */
    cr->set_source_rgb(0.5, 0.5, 0.5);
    cr->set_line_width(1.0);
    for (int i = 0; i <= 5; ++i) {
        double x = mx + (bw / 5.0) * i;
        cr->move_to(x, my);
        cr->line_to(x, my + bh);
        cr->stroke();
    }

    /* Eixo Y - amplitude */
    cr->set_source_rgb(0.5, 0.5, 0.5);
    cr->set_line_width(1.0);
    for (int i = 0; i <= 5; ++i) {
        double y = my + bh - (bh / 5.0) * i;
        cr->move_to(mx, y);
        cr->line_to(mx + bw, y);
        cr->stroke();
    }

    /* Desenhar curva de magnitude */
    if (_magnitude_db.size() > 1) {
        cr->set_source_rgb(0.0, 1.0, 1.0); /* Ciano */
        cr->set_line_width(2.0);

        double prev_x = mx;
        double prev_y = my + bh - (_magnitude_db[0] + 120.0f) / 120.0f * bh;

        for (size_t i = 1; i < _magnitude_db.size(); ++i) {
            double x = mx + (bw * i) / (_magnitude_db.size() - 1);
            double y = my + bh - (_magnitude_db[i] + 120.0f) / 120.0f * bh;
            cr->line_to(x, y);
            prev_x = x;
            prev_y = y;
        }
        cr->stroke();
    }

    /* Rótulos */
    cr->set_source_rgb(0.7, 0.7, 0.7);
    cr->select_font_face("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_NORMAL);
    cr->set_font_size(10);

    /* Rótulos X */
    for (int i = 0; i <= 5; ++i) {
        double x = mx + (bw / 5.0) * i;
        double freq = 20.0 * std::pow(20000.0 / 20.0, i / 5.0);
        cr->move_to(x - 20, my + bh + 15);
        cr->show_text(Glib::ustring::format((int)freq).c_str());
    }

    /* Rótulos Y */
    for (int i = 0; i <= 5; ++i) {
        double y = my + bh - (bh / 5.0) * i;
        double db_val = -120.0 + (i * 30.0);
        cr->move_to(mx - 35, y + 4);
        cr->show_text(Glib::ustring::format((int)db_val).append(" dB").c_str());
    }

    return true;
}

} // namespace spook