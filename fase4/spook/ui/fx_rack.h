/* SPECTER: painel de efeitos de um canal (embutível ou em diálogo). */
#pragma once
#include <string>
#include <gtkmm.h>

namespace ARDOUR { class Session; }

namespace spook {

class FxRack;

/* Cria o painel como widget embutível (abas Voz/FX). O chamador deve
 * Gtk::manage/pack o retorno e chamar set_session quando a sessão mudar. */
FxRack* make_fx_rack (ARDOUR::Session* s, std::string const& route);
Gtk::Widget* fx_rack_widget (FxRack* rack);
void fx_rack_set_session (FxRack* rack, ARDOUR::Session* s);
void fx_rack_set_route (FxRack* rack, std::string const& route);
void fx_rack_refresh (FxRack* rack);
void fx_rack_select_plugin (FxRack* rack, int n);
int fx_rack_selected_plugin (FxRack* rack);
std::string fx_rack_route (FxRack* rack);

/* Compatibilidade: abre o mesmo painel numa janela modal (uso legado). */
void open_fx_rack (Gtk::Window& parent, ARDOUR::Session*, std::string const& route);
}
