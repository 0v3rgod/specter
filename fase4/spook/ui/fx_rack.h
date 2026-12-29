/* SPECTER: janela de efeitos de um canal. */
#pragma once
#include <string>
#include <gtkmm.h>

namespace ARDOUR { class Session; }

namespace spook {
/* Modal de propósito: a sessão não pode ser fechada com o rack aberto. */
void open_fx_rack (Gtk::Window& parent, ARDOUR::Session*, std::string const& route);
}
