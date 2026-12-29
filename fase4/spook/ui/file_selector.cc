/* SPECTER: seletor de arquivo para IR/NAM */ 
#include "ui/file_selector.h"
#include <gtkmm/filechooserdialog.h>

namespace spook {

FileSelector::FileSelector (const std::string& title, const std::string& action_string)
    : Gtk::FileChooserDialog (title, Gtk::FILE_CHOOSER_ACTION_OPEN)
{
    set_default_response (-5);
    add_button ("Cancelar", -6);

    set_filename ("/home");
}

FileSelector::~FileSelector ()
{}

} // namespace spook