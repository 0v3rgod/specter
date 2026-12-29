/* SPECTER: seletor de arquivo para IR/NAM */ 
#pragma once
#include <gtkmm.h>
#include <string>

namespace spook {

class FileSelector : public Gtk::FileChooserDialog {
public:
    FileSelector (const std::string& title, const std::string& action_string);
    virtual ~FileSelector ();

    std::string get_filename () const { return _filename; }

private:
    std::string _filename;
};

} // namespace spook