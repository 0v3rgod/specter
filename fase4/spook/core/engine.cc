#include "core/engine.h"
#include "core/log.h"

#include <cstdlib>
#include <exception>
#include <stdio.h>
#include <string.h>

#include <glibmm.h>

#include "pbd/pbd.h"

#include "ardour/ardour.h"
#include "ardour/audio_backend.h"
#include "ardour/audio_track.h"
#include "ardour/audioengine.h"
#include "ardour/route.h"
#include "ardour/session.h"
#include "ardour/session_event.h"
#include "ardour/types.h"

/* O libardour deixa vstfx_* indefinidos de proposito (headless/misc.cc); quem
 * linka tem de fornecer. Vale para qualquer binario nosso. */
#include "ardour/vst_types.h"

#include "ardour/plugin_insert.h"

#include "core/sandbox.h"
int  vstfx_init (void*) { return 0; }
void vstfx_exit () {}
void vstfx_destroy_editor (VSTState*) {}

using namespace ARDOUR;

namespace spook {

/* -------------------- caminhos do runtime embutido -------------------- */

std::string
exe_dir ()
{
	char buf[4096];
	const ssize_t n = ::readlink ("/proc/self/exe", buf, sizeof (buf) - 1);
	if (n <= 0) { return std::string (); }
	buf[n] = '\0';
	const std::string p (buf);
	const std::string::size_type slash = p.rfind ('/');
	return slash == std::string::npos ? std::string () : p.substr (0, slash);
}

std::string
vendor_dir ()
{
	return exe_dir () + "/vendor/ardour";
}

namespace {

bool
_dir_ok (const std::string& p)
{
	struct stat st;
	return ::stat (p.c_str (), &st) == 0 && S_ISDIR (st.st_mode);
}

void
_setenv_unless_set (const char* k, const std::string& v)
{
	if (!std::getenv (k)) { ::setenv (k, v.c_str (), 1); }
}

} /* namespace */

void
setup_env_defaults ()
{
	const std::string v = vendor_dir ();
	const bool embutido = _dir_ok (v + "/lib");

	const std::string libroot  = embutido ? v + "/lib" : "/usr/lib/ardour9";
	const std::string dataroot = (embutido && _dir_ok (v + "/share")) ? v + "/share" : "/usr/share/ardour9";
	const std::string confroot = (embutido && _dir_ok (v + "/etc")) ? v + "/etc" : "/etc/ardour9";

	_setenv_unless_set ("ARDOUR_DLL_PATH", libroot);
	_setenv_unless_set ("ARDOUR_DATA_PATH", dataroot);
	_setenv_unless_set ("ARDOUR_CONFIG_PATH", confroot);
	_setenv_unless_set ("VAMP_PATH", libroot + "/vamp");
}

std::string
locale_dir ()
{
	if (const char* d = std::getenv ("ARDOUR_DATA_PATH")) {
		const std::string cand = std::string (d) + "/locale";
		if (_dir_ok (cand)) { return cand; }
	}
	const std::string vend = vendor_dir () + "/share/locale";
	if (_dir_ok (vend)) { return vend; }
	return "/usr/share/ardour9/locale";
}

Engine::Engine ()
	: _engine (0)
	, _session (0)
	, _initialised (false)
{
}

Engine::~Engine ()
{
	shutdown ();
}

bool
Engine::init (std::string const& localedir, std::string& err)
{
	if (_initialised) { return true; }

	/* Garante ARDOUR_DLL_PATH/DATA_PATH/CONFIG_PATH/VAMP_PATH apontando para o
	 * vendor embutido (ou sistema) mesmo se o chamador tiver esquecido. */
	setup_env_defaults ();

	std::string ldir = localedir;
	if (!_dir_ok (ldir)) {
		const std::string alt = locale_dir ();
		if (_dir_ok (alt)) { ldir = alt; }
	}

	log_install ();

	if (!ARDOUR::init (false, ldir.c_str ())) {
		err = "ARDOUR::init() falhou";
		return false;
	}
	SessionEvent::create_per_thread_pool ("spook", 512);
	_initialised = true;
	return true;
}

void
Engine::shutdown ()
{
	if (!_initialised) {
		/* Nada inicializado: nao ha singleton para soltar. */
		_engine = 0;
		_session = 0;
		return;
	}

	/* ORDEM IMPORTA: a sessao e o motor tem de morrer ANTES do
	 * ARDOUR::cleanup(), que por sua vez apaga o singleton AudioEngine
	 * (audioengine.cc:859 AudioEngine::destroy()). Sem isso o destrutor
	 * tocaria em ponteiro morto (SIGSEGV em pc=0). */
	close_session ();
	stop_engine ();

	ARDOUR::cleanup ();

	_engine = 0;
	_session = 0;
	_initialised = false;
}

std::vector<std::string>
Engine::available_backends ()
{
	std::vector<std::string> out;
	if (!_engine) { _engine = AudioEngine::create (); }
	std::vector<const AudioBackendInfo*> bs = _engine->available_backends ();
	for (size_t i = 0; i < bs.size (); ++i) { out.push_back (bs[i]->name); }

	/* O Dummy e filtrado por Config->hide_dummy_backend() (audioengine.cc:961). Ele
	 * NAO aparece na lista mas funciona via set_backend() — e o nosso modo seguro de
	 * testar sem tocar em som. */
	bool has_dummy = false;
	for (size_t i = 0; i < out.size (); ++i) {
		if (out[i] == "None (Dummy)") { has_dummy = true; }
	}
	if (!has_dummy) { out.push_back ("None (Dummy)"); }
	return out;
}

std::vector<BackendEntry>
Engine::backend_details ()
{
	std::vector<BackendEntry> out;
	if (!_engine) { _engine = AudioEngine::create (); }
	std::vector<const AudioBackendInfo*> bs = _engine->available_backends ();
	for (size_t i = 0; i < bs.size (); ++i) {
		BackendEntry e;
		e.name = bs[i]->name;
		/* AudioBackendInfo nao tem descricao textual; o que ele diz de si
		 * mesmo e se esta disponivel e se ja esta configurado. */
		bool av = bs[i]->available      ? bs[i]->available ()             : true;
		bool cf = bs[i]->already_configured ? bs[i]->already_configured () : false;
		e.description = std::string (av ? "disponivel" : "indisponivel")
		              + (cf ? " · ja configurado" : "");
		out.push_back (e);
	}
	return out;
}

bool
Engine::select_backend (std::string const& name, std::string const& device, std::string& err)
{
	if (!_initialised) { err = "ARDOUR::init() nao foi chamado"; return false; }
	if (!_engine) { _engine = AudioEngine::create (); }
	if (engine_running ()) { stop_engine (); }

	if (!_engine->set_backend (name, "spook-audio", device)) {
		err = "nao consegui set_backend(\"" + name + "\")";
		return false;
	}
	/* O device nao vai pelos argumentos do set_backend: o instantiate() do
	 * backend ALSA ignora o 2o argumento (ver audioengine.cc). O caminho
	 * oficial e set_device_name(), depois do backend criado e antes do
	 * start() — sem isto o campo Dispositivo da aba ENGINE nao tem efeito.
	 * Retorno: >0 = nome invalido (ALSA); <0 = backend nao usa device (JACK). */
	if (!device.empty ()) {
		int dr = _engine->set_device_name (device);
		if (dr > 0) {
			err = "dispositivo nao encontrado: \"" + device + "\" (" + name + ")";
			return false;
		}
		if (dr < 0) {
			log_line ("[ENGINE] backend " + name + " nao usa dispositivo — ignorando \"" + device + "\"");
		}
	}
	log_line ("[ENGINE] backend = " + name + (device.empty () ? "" : (" device=" + device)));
	return true;
}

bool
Engine::start_engine (std::string& err)
{
	if (!_engine) { err = "sem AudioEngine"; return false; }
	if (_engine->start () != 0) {
		err = "o motor nao subiu";
		return false;
	}
	log_line ("[ENGINE] motor no ar: " + _engine->current_backend_name ());
	return true;
}

void
Engine::stop_engine ()
{
	if (!_initialised || !_engine) { return; }
	/* NAO remover a sessao do AudioEngine aqui. O stop() do libardour foi
	 * desenhado para o ciclo parar/religar com a sessao aberta: ele chama
	 * Session::engine_halted() (para o transporte, desarma a gravacao e
	 * salva os dados capturados) mantendo o handle da sessao, e no proximo
	 * start() emite Running, que reinicia a FSM da sessao e restaura as
	 * conexoes de hardware. Remover a sessao antes do stop() quebrava
	 * esse ciclo: a SPECTER continuava com _session "aberta", mas o motor
	 * nunca mais a processava. Quem tira a sessao do motor e o
	 * close_session() (o destrutor da Session tambem chama remove_session). */
	if (_engine->running ()) { _engine->stop (); }
	log_line ("[ENGINE] motor parado");
}

bool
Engine::engine_running () const
{
	return _engine && _engine->running ();
}

std::string
Engine::backend_name () const
{
	if (!_engine) { return ""; }
	return _engine->current_backend_name ();
}

double
Engine::sample_rate () const
{
	if (!_engine) { return 0; }
	return _engine->sample_rate ();
}

bool
Engine::open_session (std::string const& dir, std::string const& snapshot, std::string& err)
{
	if (!_engine) { err = "sem AudioEngine"; return false; }
	if (!engine_running ()) { err = "o motor precisa estar no ar"; return false; }

	close_session ();

	try {
		/* Diretorio inexistente => o motor CRIA a sessao
		 * (_is_new = !Glib::file_test(_path, IS_DIR), session_state.cc:178). */
		_session = new Session (*_engine, dir, snapshot);
	} catch (std::exception& e) {
		_session = 0;
		err = std::string ("erro ao abrir a sessao: ") + e.what ();
		return false;
	}

	_engine->set_session (_session);
	Glib::usleep (300000);

	log_line ("[SESSAO] \"" + _session->name () + "\" @ "
	          + std::to_string ((long) _session->sample_rate ()) + " Hz");
	return true;
}

void
Engine::close_session ()
{
	if (!_session) { return; }
	if (_engine) { _engine->remove_session (); }
	delete _session;
	_session = 0;
}

void
Engine::set_autosave_interval (unsigned seconds)
{
	_autosave_interval_ms = seconds * 1000u;
}

unsigned
Engine::autosave_interval () const
{
	return _autosave_interval_ms / 1000u;
}

void
Engine::autosave_now ()
{
	if (!_session || !_session->dirty ()) { return; }
	if (_session->save_state () != 0) {
		log_line ("[AUTOSAVE] falha ao salvar estado da sessao");
	}
}

std::string
Engine::session_name () const
{
	return _session ? _session->name () : "";
}

double
Engine::session_sample_rate () const
{
	return _session ? (double) _session->sample_rate () : 0.0;
}

std::string
Engine::session_path () const
{
	return _session ? _session->path () : "";
}

std::vector<std::string>
Engine::route_names () const
{
	std::vector<std::string> out;
	if (!_session) { return out; }
	std::shared_ptr<RouteList const> routes = _session->get_routes ();
	for (RouteList::const_iterator i = routes->begin (); i != routes->end (); ++i) {
		out.push_back ((*i)->name ());
	}
	return out;
}

std::vector<std::string>
Engine::list_routes () const
{
	if (!_session) { return {}; }
	std::vector<std::string> out;
	std::shared_ptr<RouteList const> routes = _session->get_routes ();
	for (RouteList::const_iterator i = routes->begin (); i != routes->end (); ++i) {
		out.push_back ((*i)->name ());
	}
	return out;
}

std::vector<std::string>
Engine::list_sends (std::string const& route_name)
{
	if (!_session) { return {}; }
	std::vector<std::string> out;
	/* TODO: implementar busca real de sends por nome de rota */
	/* Por enquanto, devolve sends da master */
	if (route_name == "Master") {
		/* Placeholder: sends reais virão do session API */
		out.push_back ("Send 1");
		out.push_back ("Send 2");
	}
	return out;
}

bool
Engine::add_send (std::string const& route_name, std::string const& plugin_uri, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	std::shared_ptr<Route> r = _session->route_by_name (route_name);
	if (!r) { err = "canal nao encontrado: " + route_name; return false; }

	if (!is_plugin_allowed (plugin_uri)) { err = "plugin fora da sandbox (nao permitido): " + plugin_uri; return false; }

	PluginPtr p = find_plugin (*_session, plugin_uri, ARDOUR::LV2);
	if (!p) { p = find_plugin (*_session, plugin_uri, ARDOUR::VST3); }
	if (!p) { err = "plugin nao carregou: " + plugin_uri; return false; }

	/* Os headers do repo (Ardour git) medem 18192 bytes, mas a lib
	 * vendorizada (9.8) aloca 18248 uteis para o PluginInsert: o
	 * construtor dela escreve alem do nosso sizeof e corrompe o heap.
	 * Alocamos com folga e destruimos manualmente via deleter. */
	const size_t slack = 65536;
	void* mem = ::operator new (sizeof (PluginInsert) + slack);
	PluginInsert* raw = new (mem) PluginInsert (*_session, *r, p);
	std::shared_ptr<PluginInsert> holder (raw, [mem] (PluginInsert* q) {
		q->~PluginInsert ();
		::operator delete (mem);
	});

	/* Adicionar como processador do tipo send (apos o fader) */
	auto proc = std::static_pointer_cast<ARDOUR::Processor> (holder);
	if (r->add_processor (proc, PostFader) != 0) {
		err = "motor recusou a adicionar o processador";
		::operator delete (mem);
		return false;
	}

	_session->set_dirty ();
	return true;
}

bool
Engine::remove_send (std::string const& route_name, unsigned send_idx, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	std::shared_ptr<Route> r = _session->route_by_name (route_name);
	if (!r) { err = "canal nao encontrado: " + route_name; return false; }

	/* Remover o processador n-ésimo da cadeia da rota usando foreach_processor */
	std::shared_ptr<Processor> target;
	unsigned idx = 0;
	r->foreach_processor ([&] (std::weak_ptr<Processor> wp) {
		if (wp.expired ()) { ++idx; return; }
		auto p = wp.lock ();
		if (!p) { ++idx; return; }
		if (idx == send_idx) { target = p; }
		++idx;
	});

	if (!target) {
		err = "indice de send invalido (max " + std::to_string (idx - 1) + ")";
		return false;
	}

	if (r->remove_processor (target) != 0) {
		err = "motor recusou a remover o processador";
		return false;
	}

	_session->set_dirty ();
	return true;
}

bool
Engine::set_parameter_automation (std::string const& route_name, unsigned plugin_n, unsigned param_idx, float value, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	std::shared_ptr<Route> r = _session->route_by_name (route_name);
	if (!r) { err = "canal nao encontrado: " + route_name; return false; }

	/* Encontrar o plugin insert n-ésimo na rota */
	std::shared_ptr<PluginInsert> pi;
	unsigned idx = 0;
	r->foreach_processor ([&] (std::weak_ptr<Processor> wp) {
		if (wp.expired ()) { ++idx; return; }
		auto p = wp.lock ();
		if (!p) { ++idx; return; }
		if (idx == plugin_n) { pi = std::static_pointer_cast<PluginInsert> (p); }
		++idx;
	});

	if (!pi) {
		err = "indice de plugin invalido (max " + std::to_string (idx - 1) + ")";
		return false;
	}

	/* Obter o AutomationControl no porto especificado via PluginInsert::control()
	 * usando o mesmo padrão do fx::control_of (anonymous namespace em fx.cc). */
	auto ctrl = pi->control (Evoral::Parameter (PluginAutomation, 0, param_idx));
	auto ac = std::dynamic_pointer_cast<AutomationControl> (ctrl);
	if (!ac) {
		err = "parametro nao encontrado nao automacaovel";
		return false;
	}

	ac->set_value (value, PBD::Controllable::NoGroup);
	_session->set_dirty ();
	return true;
}

bool
Engine::get_parameter_automation (std::string const& route_name, unsigned plugin_n, unsigned param_idx, float& value, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	std::shared_ptr<Route> r = _session->route_by_name (route_name);
	if (!r) { err = "canal nao encontrado: " + route_name; return false; }

	/* Encontrar o plugin insert n-ésimo na rota */
	std::shared_ptr<PluginInsert> pi;
	unsigned idx = 0;
	r->foreach_processor ([&] (std::weak_ptr<Processor> wp) {
		if (wp.expired ()) { ++idx; return; }
		auto p = wp.lock ();
		if (!p) { ++idx; return; }
		if (idx == plugin_n) { pi = std::static_pointer_cast<PluginInsert> (p); }
		++idx;
	});

	if (!pi) {
		err = "indice de plugin invalido (max " + std::to_string (idx - 1) + ")";
		return false;
	}

	/* Obter o AutomationControl no porto especificado via PluginInsert::control()
	 * usando o mesmo padrão do fx::control_of (anonymous namespace em fx.cc). */
	auto ctrl = pi->control (Evoral::Parameter (PluginAutomation, 0, param_idx));
	auto ac = std::dynamic_pointer_cast<AutomationControl> (ctrl);
	if (!ac) {
		err = "parametro nao encontrado nao automacaovel";
		return false;
	}

	value = ac->get_value ();
	return true;
}

bool
Engine::set_sidechain (std::string const& route_name, unsigned plugin_n, unsigned send_n, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }
	/* TODO: implementar sidechain real */
	err = "sidechain nao implementado ainda";
	return false;
}

bool
Engine::set_sidechain_enabled (std::string const& route_name, unsigned plugin_n, bool enabled, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }
	/* TODO: implementar sidechain enable real */
	err = "sidechain enable nao implementado ainda";
	return false;
}

bool
Engine::save_chain (std::string const& chain_name, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	char path[4096];
	snprintf (path, sizeof(path), "%s/.config/specter/chains/%s.txt", exe_dir ().c_str (), chain_name.c_str ());

	/* Coletar a cadeia atual da rota master */
	std::vector<fx::Slot> chain = list_plugin_chain ("");

	FILE* out = fopen (path, "w");
	if (!out) { err = "falha ao abrir " + std::string (path); return false; }

	fprintf (out, "# SPECTER chain file: %s\n", chain_name.c_str ());
	for (auto const& slot : chain) {
		fprintf (out, "plugin:%s\n", slot.name.c_str ());
		fprintf (out, "enabled:%d\n", slot.enabled ? 1 : 0);
	}
	fclose (out);

	log_line ("[CHAIN] cadeia salva: " + std::string (path));
	return true;
}

bool
Engine::load_chain (std::string const& chain_name, std::string& err)
{
	if (!_session) { err = "nenhuma sessao aberta"; return false; }

	char path[4096];
	snprintf (path, sizeof(path), "%s/.config/specter/chains/%s.txt", exe_dir ().c_str (), chain_name.c_str ());

	/* Verificar se o arquivo existe usando access */
	if (access (path, F_OK) != 0) { err = "cadeia nao encontrada: " + std::string (path); return false; }

	FILE* in = fopen (path, "r");
	if (!in) { err = "falha ao ler " + std::string (path); return false; }

	char line[1024];
	std::vector<std::string> plugins;
	while (fgets (line, sizeof(line), in)) {
		/* Remover newline */
		line[strcspn (line, "\n")] = 0;
		if (strncmp (line, "plugin:", 7) == 0) {
			plugins.push_back (line + 7);
		}
	}
	fclose (in);

	/* Carregar a cadeia na rota Master */
	if (plugins.empty ()) {
		log_line ("[CHAIN] cadeia vazia: " + std::string (path));
		log_line ("[CHAIN] cadeia carregada: " + std::string (path));
		return true;
	}

	std::shared_ptr<Route> master = _session->master_out ();
	if (!master) { err = "nenhum bus master disponível"; return false; }

	for (auto const& uri : plugins) {
		std::string chain_err;
		if (!Engine::add_send ("Master", uri, chain_err)) {
			log_line ("[CHAIN] aviso: não foi possível adicionar plugin da cadeia: " + chain_err);
		}
	}

	log_line ("[CHAIN] cadeia carregada: " + std::string (path));
	_session->set_dirty ();
	return true;
}

std::vector<std::string>
Engine::list_chains ()
{
	std::vector<std::string> out;

	/* Procurar por arquivos .txt em .config/specter/chains/ */
	/* Caminho simples: usamos o diretório home do usuário */
	const char* home = getenv ("HOME");
	if (!home) { return out; }

	char dir[4096];
	snprintf (dir, sizeof(dir), "%s/.config/specter/chains", home);

	DIR* dp = opendir (dir);
	if (!dp) { return out; }

	struct dirent* de;
	while ((de = readdir (dp)) != NULL) {
		if (de->d_name && strstr (de->d_name, ".txt")) {
			out.push_back (std::string (de->d_name).erase (std::string (de->d_name).find (".txt")));
		}
	}
	closedir (dp);
	return out;
}

std::vector<fx::Slot>
Engine::list_plugin_chain (std::string const& route)
{
	/* Delegar para o fx::list do session */
	if (!_session) { return {}; }
	return fx::list (_session, route);
}

std::vector<std::string>
Engine::add_audio_track (std::string const& name, unsigned int nchan)
{
	std::vector<std::string> out;
	if (!_session) { return out; }
	AudioTrackList tl = _session->new_audio_track (nchan, nchan, std::shared_ptr<RouteGroup> (),
	                                               1, name, PresentationInfo::max_order);
	for (AudioTrackList::iterator i = tl.begin (); i != tl.end (); ++i) {
		out.push_back ((*i)->name ());
	}
	return out;
}

} // namespace spook
