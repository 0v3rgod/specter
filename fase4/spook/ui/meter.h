/* SPECTER: medidor LUFS/True Peak/RMS */ 
#pragma once
#include <gtkmm.h>
#include <cairomm/cairomm.h>

namespace spook {

struct MeterReading {
    double lufs = 0.0;
    double true_peak = 0.0;
    double rms = 0.0;
};

class MeterView : public Gtk::DrawingArea {
public:
    MeterView();
    virtual ~MeterView();

    void update_readings(const MeterReading& r);

protected:
    bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

private:
    MeterReading _reading;
    double _meter_height = 80.0;
    double _margin = 20.0;
};

} // namespace spook