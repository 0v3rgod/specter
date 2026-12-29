/* SPECTER: analisador de espectro FFT */ 
#pragma once
#include <gtkmm.h>
#include <cairomm/cairomm.h>
#include <vector>
#include <complex>
#include <cmath>

namespace spook {

static constexpr int SPECTRUM_WIDTH = 800;
static constexpr int SPECTRUM_HEIGHT = 200;
static constexpr int FFT_SIZE = 1024;
static constexpr int NUM_BINS = FFT_SIZE / 2;

class SpectrumView : public Gtk::DrawingArea {
public:
    SpectrumView();
    virtual ~SpectrumView();

    void update_fft(const std::vector<float>& pcm_data, int nframes);

protected:
    bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

private:
    std::vector<float> _magnitude_db;
    int   _sr = 48000;
    int   _margin_left = 40;
    int   _margin_top = 20;
    int   _margin_right = 20;
    int   _margin_bottom = 40;
};

} // namespace spook