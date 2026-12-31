/* SPECTER: equalizador grafico Cairo */
#pragma once
#include <gtkmm.h>
#include <cairomm/cairomm.h>
#include <vector>
#include <string>

namespace spook {

struct EqBand {
	std::string label;   // nome do parametro (Frequency, Gain, etc)
	float frequency;     // frequencia em Hz
	float gain;          // ganho em dB
	float q;             // bandwidth/Q
	bool        enabled; // banda ativa
};

class EqView : public Gtk::DrawingArea {
public:
	EqView ();
	virtual ~EqView ();

	/* Definir as bandas do equalizador (a partir dos parâmetros do plugin) */
	void set_bands (const std::vector<EqBand>& bands);

protected:
	/* Cairo draw callback */
	bool on_draw (const Cairo::RefPtr<Cairo::Context>& cr) override;

private:
	std::vector<EqBand> _bands;
	int   _width  = 200;
	int   _height = 150;
	float _margin = 20.0f;
};

} // namespace spook
