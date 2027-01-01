/*
 * SPECTER — janela principal (gtkmm-3.0)
 *
 * Aqui mora SÓ a UI. O motor (libardour) está em core/engine.cc e o mixer do
 * hardware em core/scarlett.cc — nenhum header de toolkit vaza para eles.
 *
 * O visual imita uma DAW de verdade: barra de transporte com botões redondos e
 * LEDs, abas com sublinhado de acento, "channel strips" com fader vertical para
 * o mixer do hardware, medidor de CPU real e barra de status com readouts.
 * Todo o tema está em kCss (abaixo), aplicado por cima do tema do sistema.
 */

#include "ui/main_window.h"
#include "core/fx.h"
#include "core/log.h"
#include "core/plugins.h"
#include "core/gain_stage.h"
#include "ui/fx_rack.h"
#include "ui/knob.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cmath>
#include <ctime>
#include <thread>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

#include <glibmm.h>
#include <cairomm/context.h>
#include <gdk/gdkkeysyms.h>

namespace spook {

namespace {

/* ===================================================================== TEMA
 *
 * Paleta (inspirada num estúdio à noite):
 *   fundo      #0b0d12   painel   #101420   cartão  #161b26
 *   borda      #232a3a   texto    #e6e9ef   fraco   #7f8798
 *   marca      #ff3d8b (rosa SPOOK)   acento 2 #34e1e1 (ciano)
 *   ligado     #25e08a   alerta   #ffb020   erro    #ff5566
 */
/* Zoom base controlado via GTK CssProvider dinâmico */
static double g_zoom_factor = 1.0;

/* Ordem do notebook principal: áreas de trabalho primeiro, utilitários depois. */
enum {
	kTabArrange = 0,
	kTabMixer,
	kTabVoice,
	kTabFx,
	kTabMaster,
	kTabSession,
	kTabActions,
	kTabEngine,
	kTabScarlett,
	kTabPlugins,
	kTabLog
};

const char* const kCssBase = R"CSS(
* {
  font-family: "JetBrains Mono", "JetBrainsMono NF", "DejaVu Sans Mono", monospace;
  font-size: 14px;
}
window.spook-window { background-color: #0b0d12; }
.spook-root { background-color: #0b0d12; color: #e6e9ef; }
.spook-glyph { font-family: "DejaVu Sans", "Symbola", sans-serif; font-size: 14px; }

/* ------------------------------------------------------------- cabeçalho */
.spook-header { background-color: #101420; border-bottom: 2px solid #232a3a; padding: 12px 16px; }
.spook-logo { color: #ff3d8b; font-size: 22px; }
.spook-title { color: #f4f6fa; font-size: 18px; font-weight: 700; letter-spacing: 0.5px; }
.spook-sub { color: #34e1e1; font-size: 10px; font-weight: 500; letter-spacing: 1px; }
.spook-ruler { color: #4a5163; font-size: 10px; letter-spacing: 2px; }
.spook-clock { color: #e6e9ef; font-size: 15px; font-weight: 700; }

/* LED/chip de estado - mais destaque */
.spook-led {
  font-size: 9px; font-weight: 700; letter-spacing: 1px;
  padding: 4px 10px; border-radius: 12px;
  background-color: #141926; color: #5f6779; border: 2px solid #232a3a;
}
.spook-led.on   { background-color: #25e08a; color: #06140d; border-color: #25e08a; }
.spook-led.warn { background-color: #ffb020; color: #1a1200; border-color: #ffb020; }
.spook-led.err  { color: #ff5566; border-color: #ff5566; background-color: #1b1116; }
.spook-led.off  { color: #5f6779; }

/* ------------------------------------------------------------ transporte */
.spook-transport { background-color: #0a0e16; border-bottom: 2px solid #232a3a; padding: 10px 16px; }
button.spook-tbtn {
  min-width: 44px; min-height: 44px; padding: 0;
  border-radius: 22px; border: 2px solid #2b3346;
  background-image: none; background-color: #1a2030; color: #cfd6e2;
}
button.spook-tbtn:hover { background-color: #232b3f; border-color: #3b455e; color: #ffffff; }
button.spook-tbtn:active { background-color: #10141d; }
button.spook-tbtn:focus { outline: none; border-color: #ff3d8b; }
button.spook-tbtn:disabled { background-color: #12161f; color: #454c5c; border-color: #1d2331; }
button.spook-tbtn.play { background-color: #25e08a; color: #06140d; border-color: #25e08a; }
button.spook-tbtn.play:hover { background-color: #3deaa6; }
button.spook-tbtn.armed { background-color: #ff3d8b; color: #16050d; border-color: #ff5ea0; }
button.spook-tbtn.stop { background-color: #2a3346; color: #e6e9ef; }
button.spook-tbtn.rec  { background-color: #d63a4a; color: #fff0f0; border-color: #ff5566; }
button.spook-tbtn.rec:hover { background-color: #e64a5a; }
button.spook-tbtn.panic { background-color: #1a2030; color: #ffb020; border-color: #4a3a17; }

/* readout de transporte (label pequeno em cima, valor em destaque) */
.spook-readout { background-color: #0a0d14; border: 2px solid #232a3a; border-radius: 8px; padding: 4px 12px; }
.spook-readout .rl { color: #667089; font-size: 9px; letter-spacing: 1px; }
.spook-readout .rv { color: #d7dce6; font-size: 12px; font-weight: 700; }
.spook-readout.acc .rv { color: #34e1e1; }
.spook-readout:focus { border-color: #ff3d8b; }

/* --------------------------------------------------------------- cartões */
.spook-card { background-color: #161b26; border: 1px solid #2a3446; border-radius: 12px; padding: 14px; }
.spook-card.tight { padding: 10px; }
.spook-card-title { color: #34e1e1; font-size: 11px; font-weight: 700; letter-spacing: 1px; }
.spook-strong { color: #e6e9ef; font-size: 13px; font-weight: 700; }
.spook-dim { color: #8b93a5; font-size: 11px; }
.spook-ok { color: #25e08a; }
.spook-warn { color: #ffb020; }
.spook-err { color: #ff5566; }
.spook-cyan { color: #34e1e1; }
.spook-pink { color: #ff3d8b; }

/* ------------------------------------------------------- abas (notebook) */
notebook.spook-tabs { background-color: transparent; border: none; }
notebook.spook-tabs > header { background-color: #0c1018; border-bottom: 2px solid #232a3a; padding: 0 8px; }
notebook.spook-tabs > header > tabs > tab {
  padding: 12px 22px; color: #7f8798; background-color: transparent;
  border: none; border-bottom: 3px solid transparent; border-radius: 0;
  font-weight: 600; font-size: 10px; letter-spacing: 0.5px;
}
notebook.spook-tabs > header > tabs > tab:hover { color: #e6e9ef; }
notebook.spook-tabs > header > tabs > tab:checked { color: #ff3d8b; border-bottom: 3px solid #ff3d8b; }
notebook.spook-tabs > stack { background-color: #0b0d12; padding: 0; }

/* --------------------------------------------------------- channel strip */
.spook-strip {
  background-color: #121722; border: 1px solid #2a3446; border-radius: 10px;
  padding: 8px 6px;
}
.spook-strip-name {
  color: #9aa3b5; font-size: 9px; font-weight: 700; letter-spacing: 0.5px;
}
.spook-strip-name.hot { color: #34e1e1; }
.spook-strip-val { color: #d7dce6; font-size: 12px; font-weight: 700; }
.spook-strip-unit { color: #667089; font-size: 9px; }
.spook-strip.ro { border-color: #1d2331; background-color: #0f141d; }
.spook-strip.ro .spook-strip-name { color: #5f6779; }
.spook-strip.ro .spook-strip-val { color: #6b7486; }
.spook-strip.arm { border-color: #3a2a4a; background-color: #16101a; }
.spook-strip.arm .spook-strip-val { color: #34e1e1; }
.spook-badge {
  font-size: 8px; font-weight: 700; padding: 2px 8px; border-radius: 8px;
  background-color: #1b2130; color: #8b93a5; border: 1px solid #2a3446;
}
.spook-badge.lv2  { color: #34e1e1; border-color: #1f5b5b; background-color: #0f1f22; }
.spook-badge.ladspa { color: #b98bff; border-color: #4a3a6b; background-color: #171226; }
.spook-badge.vst  { color: #ff9f43; border-color: #5b3d1a; background-color: #211609; }
.spook-badge.lua  { color: #25e08a; border-color: #1f5b3f; background-color: #0d1f16; }
.spook-badge.other { color: #9aa3b5; }

/* --------------------------------------------------------- faders/botões */
scale.trough-cyn trough { background-color: #080b10; border: 2px solid #232a3a; border-radius: 5px; min-width: 7px; }
scale.trough-cyn highlight { background-color: #34e1e1; border-radius: 5px; }
scale.trough-cyn slider {
  min-width: 28px; min-height: 14px;
  background-image: none; background-color: #e8edf5;
  border: 2px solid #8b93a5; border-radius: 4px;
}
scale.trough-cyn slider:hover { background-color: #ffffff; border-color: #a0aac0; }
scale:disabled highlight { background-color: #2a3143; }
scale:disabled slider { background-color: #59617a; }

/* medidor de CPU */
levelbar trough { background-color: #080b10; border: 2px solid #232a3a; border-radius: 4px; padding: 1px; }
levelbar block.filled { background-color: #34e1e1; border: none; border-radius: 3px; min-height: 10px; }
levelbar.discrete block.filled { background-color: #34e1e1; }

/* NÍVEIS do mixer do hardware (Level Meter do Scarlett) */
.spook-meter-tit { color: #7f8798; font-size: 9px; font-weight: 700; letter-spacing: 1px; }
.spook-meter-tit.forte { color: #34e1e1; }
levelbar.spook-vu trough { min-height: 12px; min-width: 80px; background-color: #080b10; border: 1px solid #232a3a; border-radius: 3px; }
levelbar.spook-vu block.filled { background-color: #25e08a; border-radius: 2px; }
levelbar.spook-vu block.filled.high { background-color: #ffb020; }
levelbar.spook-vu block.filled.full { background-color: #ff5566; }

button.spook-btn {
  background-image: none; background-color: #161d2a; color: #d7dce6;
  border: 2px solid #2b3346; border-radius: 8px; padding: 8px 16px;
  font-size: 11px; font-weight: 700; letter-spacing: 0.5px;
}
button.spook-btn:hover { background-color: #1e283a; border-color: #3b455e; color: #fff; }
button.spook-btn:active { background-color: #0e131a; }
button.spook-btn:focus { outline: none; border-color: #ff3d8b; }
button.spook-btn:disabled { background-color: #0d1015; color: #4a5260; border-color: #1a1f2a; }
button.spook-btn.accent { background-color: #ff3d8b; color: #16050d; border-color: #ff5ea0; }
button.spook-btn.accent:hover { background-color: #ff5ea0; }
button.spook-btn.cyan { background-color: #34e1e1; color: #04161a; border-color: #34e1e1; }
button.spook-btn.cyan:hover { background-color: #5aefe9; }
button.spook-btn.danger { background-color: #d63a4a; color: #fff0f0; border-color: #ff5566; }
button.spook-btn.danger:hover { background-color: #e64a5a; }
/* estado LIGADO (Gtk::ToggleButton ativo): tem que ser inconfundível */
button.spook-btn:checked { background-color: #ff3d8b; color: #16050d; border-color: #ff5ea0; }
button.spook-btn.danger:checked { background-color: #d63a4a; color: #1b0a0e; border-color: #ff8a95; }

entry.spook-entry {
  background-image: none; background-color: #0a0d14; color: #e6e9ef;
  border: 2px solid #232a3a; border-radius: 8px; padding: 8px 12px;
}
entry.spook-entry:focus { border-color: #ff3d8b; }
entry.spook-entry:hover { border-color: #3b455e; }
combobox.spook-combo button {
  background-image: none; background-color: #0a0d14; color: #e6e9ef;
  border: 2px solid #232a3a; border-radius: 8px;
}
combobox.spook-combo button:hover { border-color: #3b455e; }
combobox.spook-combo button:focus { border-color: #ff3d8b; }

/* --------------------------------------------------------------- rodapé */
.spook-statusbar { background-color: #0c111a; border-top: 2px solid #232a3a; padding: 8px 14px; }
.spook-status { color: #b8c0d0; font-size: 12px; }
.spook-status.error { color: #ff5566; font-weight: 600; }
.spook-status-right { color: #667089; font-size: 10px; }
.spook-ver { color: #4a5163; font-size: 10px; }

/* ------------------------------------------------------------ listagens */
.spook-console { background-color: #05070a; color: #c8d2e0; }
.spook-console text { background-color: #05070a; color: #c8d2e0; }
.spook-row { padding: 6px 4px; border-bottom: 1px solid #161b26; }
.spook-row:hover { background-color: #0e131d; }
.spook-row-idx { color: #4a5163; font-size: 10px; }
entry.route-name-entry { font-weight: 700; padding: 4px 8px; border-radius: 4px; }
/* Arrange View: régua/lane são cairo para o playhead atualizar sem widgets
 * por bloco; o canvas continua responsivo até em sessões com muitas faixas. */
.arrange-canvas { background-color: #05070a; border: 2px solid #232a3a; border-radius: 8px; }
.spook-empty { color: #5f6779; font-size: 11px; }
scrollbar trough { background-color: transparent; border: none; }
scrollbar slider { background-color: #2a3143; border-radius: 6px; min-width: 8px; min-height: 8px; border: 1px solid #1a1f2a; }
scrollbar slider:hover { background-color: #3b455e; border-color: #2a3143; }

/* ------------------------------------------------------- LCD do transporte */
.spook-lcd {
  background-color: #04060b; border: 2px solid #1b2530; border-radius: 8px;
  padding: 4px 14px;
}
.spook-lcd .ll { color: #4d5a6b; font-size: 9px; letter-spacing: 1px; }
.spook-lcd .lv { color: #9fb0c0; font-size: 18px; font-weight: 700; }
.spook-lcd.acc .lv { color: #34e1e1; }
.spook-lcd.pink .lv { color: #ff5ea0; }
.spook-lcd.warn .lv { color: #ffb020; }
.spook-lcd.big .lv { font-size: 24px; }

/* -------------------------------------------------- toolbar estilo Reaper */
.spook-toolbar { background-color: #0a0e16; border-bottom: 2px solid #1b2530; padding: 8px 14px; }
button.spook-tool {
  background-image: none; background-color: #121926; color: #c8d2e0;
  border: 1px solid #22303f; border-radius: 6px; padding: 7px 12px;
  font-size: 10px; font-weight: 700; letter-spacing: 0.5px;
}
button.spook-tool:hover { background-color: #192232; border-color: #33465c; color: #fff; }
button.spook-tool:active { background-color: #0c1119; }
button.spook-tool:focus { outline: none; border-color: #ff3d8b; }
button.spook-tool:checked { background-color: #ff3d8b; color: #16050d; border-color: #ff5ea0; }
button.spook-tool.accent { color: #34e1e1; border-color: #1f4048; background-color: #0b151c; }
button.spook-tool.danger { color: #ff5566; border-color: #4a2029; background-color: #140d0f; }
.spook-tool-sep { color: #26313f; font-weight: 700; }

/* --------------------------------------------------- marcadores / regiões */
.spook-mark-row { border-bottom: 1px solid #161d29; padding: 4px 4px; }
.spook-mark-kind { color: #ffb020; font-size: 9px; font-weight: 700; letter-spacing: 0.5px; }
.spook-mark-kind.loop { color: #34e1e1; }
.spook-mark-kind.range { color: #b98bff; }
.spook-mark-pos  { color: #34e1e1; font-size: 11px; font-weight: 700; }
.spook-mark-name { color: #c8d2e0; font-size: 11px; }
button.spook-go {
  min-width: 20px; min-height: 18px; padding: 0 6px;
  background-image: none; background-color: #121d28; color: #34e1e1;
  border: 1px solid #1f4048; border-radius: 4px; font-size: 9px; font-weight: 600;
}
button.spook-go:hover { background-color: #192632; color: #fff; border-color: #2d5a5a; }
button.spook-go:focus { outline: none; border-color: #ff3d8b; }

/* ------------------------------------------------------------ mixer (tiras) */
.mixer-strip {
  background-color: #101620; border: 1px solid #2a3446; border-radius: 8px;
  padding: 8px 5px;
}
.mixer-strip.master { background-color: #17111c; border-color: #5a2a48; }
.mixer-strip.armed  { border-color: #7a2440; }
.mixer-name { color: #c8d2e0; font-size: 11px; font-weight: 700; letter-spacing: 0.3px; }
.mixer-strip.master .mixer-name { color: #ff8ab8; }
/* Track Header editável: não é label decorativo, é um nome real de Route. */
entry.mixer-name-entry { min-height: 20px; padding: 3px 6px; font-size: 11px; font-weight: 700; border-radius: 6px; }
.mixer-strip.master entry.mixer-name-entry { color: #ff8ab8; }
button.track-color { min-width: 18px; min-height: 18px; padding: 0; border-radius: 5px; border: 2px solid #2a3446; }
button.track-color colorswatch { border-radius: 3px; }
button.track-color:focus { outline: none; border-color: #ff3d8b; }
.mixer-badge {
  font-size: 8px; font-weight: 700; letter-spacing: 0.5px;
  padding: 2px 7px; border-radius: 6px;
  background-color: #1b2130; color: #8b93a5; border: 1px solid #2a3446;
}
.mixer-badge.master { color: #ff8ab8; border-color: #5a2a48; background-color: #241322; }
.mixer-badge.midi   { color: #b98bff; border-color: #43356b; background-color: #171226; }
.mixer-db { color: #34e1e1; font-size: 11px; font-weight: 700; }
.mixer-pan { color: #8b93a5; font-size: 9px; }
button.spook-ms {
  min-width: 22px; min-height: 20px; padding: 0 4px;
  background-image: none; background-color: #151e2b; color: #7f8798;
  border: 2px solid #22303f; border-radius: 4px;
  font-size: 9px; font-weight: 700;
}
button.spook-ms:hover { border-color: #3b455e; color: #fff; background-color: #192333; }
button.spook-ms:focus { outline: none; border-color: #ff3d8b; }
button.spook-ms.mute:checked { background-color: #ffb020; color: #1a1200; border-color: #ffb020; }
button.spook-ms.solo:checked { background-color: #34e1e1; color: #04161a; border-color: #34e1e1; }
button.spook-ms.arm:checked  { background-color: #ff3d8b; color: #16050d; border-color: #ff3d8b; }
scale.mixer-fader trough { background-color: #05070a; border: 2px solid #1b2530; border-radius: 4px; min-width: 6px; }
scale.mixer-fader highlight { background-color: #25e08a; border-radius: 4px; }
scale.mixer-fader slider {
  min-width: 32px; min-height: 15px;
  background-image: none; background-color: #dfe4ee;
  border: 2px solid #8794a8; border-radius: 4px;
}
scale.mixer-fader slider:hover { background-color: #e8edf5; border-color: #a0aac0; }
scale.mixer-pan trough { background-color: #05070a; border: 2px solid #1b2530; border-radius: 4px; min-height: 6px; }
scale.mixer-pan highlight { background-color: #6b7486; border-radius: 4px; }
scale.mixer-pan slider {
  min-width: 10px; min-height: 15px;
  background-image: none; background-color: #9fb0c0;
  border: 2px solid #6b7486; border-radius: 4px;
}
scale.mixer-pan slider:hover { background-color: #b0bcd8; border-color: #8794a8; }

/* ------------------------------------------------- action list do Reaper */
treeview.spook-actions { background-color: #05070a; color: #c8d2e0; }
treeview.spook-actions:selected { background-color: #1d2637; color: #ffffff; }
treeview.spook-actions header button {
  background-image: none; background-color: #0f151e; color: #7f8798;
  border: none; border-bottom: 2px solid #22303f; border-radius: 0;
  padding: 6px 10px; font-size: 10px; font-weight: 700;
}
treeview.spook-actions header button:hover { color: #e6e9ef; }
)CSS";

/* ---------------------------------------------------------------- helpers */

void
apply_zoom_css (double zoom)
{
	/* regenera CSS com zoom aplicado a font-size e padding */
	std::ostringstream css;
	css << kCssBase;
	css << R"CSS(
/* ========== ZOOM DINÂMICO ========== */
* { font-size: )CSS" << (int)(14 * zoom) << R"CSS(px; }
.spook-glyph { font-size: )CSS" << (int)(14 * zoom) << R"CSS(px; }
.spook-title { font-size: )CSS" << (int)(16 * zoom) << R"CSS(px; }
.spook-sub { font-size: )CSS" << (int)(10 * zoom) << R"CSS(px; }
.spook-ruler { font-size: )CSS" << (int)(10 * zoom) << R"CSS(px; }
.spook-clock { font-size: )CSS" << (int)(15 * zoom) << R"CSS(px; }
.spook-led { font-size: )CSS" << (int)(9 * zoom) << R"CSS(px; padding: )CSS" << (int)(3 * zoom) << R"CSS(px )CSS" << (int)(9 * zoom) << R"CSS(px; border-radius: )CSS" << (int)(10 * zoom) << R"CSS(px; }
button.spook-tbtn { min-width: )CSS" << (int)(40 * zoom) << R"CSS(px; min-height: )CSS" << (int)(40 * zoom) << R"CSS(px; border-radius: )CSS" << (int)(20 * zoom) << R"CSS(px; }
.spook-readout { border-radius: )CSS" << (int)(6 * zoom) << R"CSS(px; padding: )CSS" << (int)(3 * zoom) << R"CSS(px )CSS" << (int)(10 * zoom) << R"CSS(px; }
.spook-readout .rl { font-size: )CSS" << (int)(9 * zoom) << R"CSS(px; }
.spook-readout .rv { font-size: )CSS" << (int)(12 * zoom) << R"CSS(px; }
.spook-card { border-radius: )CSS" << (int)(10 * zoom) << R"CSS(px; padding: )CSS" << (int)(12 * zoom) << R"CSS(px; }
.spook-card.tight { padding: )CSS" << (int)(8 * zoom) << R"CSS(px; }
.spook-card-title { font-size: )CSS" << (int)(10 * zoom) << R"CSS(px; }
.spook-strong { font-size: )CSS" << (int)(12 * zoom) << R"CSS(px; }
.spook-dim { font-size: )CSS" << (int)(11 * zoom) << R"CSS(px; }
.spook-strip { border-radius: )CSS" << (int)(8 * zoom) << R"CSS(px; padding: )CSS" << (int)(6 * zoom) << R"CSS(px )CSS" << (int)(4 * zoom) << R"CSS(px; }
.spook-strip-name { font-size: )CSS" << (int)(9 * zoom) << R"CSS(px; }
.spook-strip-val { font-size: )CSS" << (int)(11 * zoom) << R"CSS(px; }
.spook-strip-unit { font-size: )CSS" << (int)(9 * zoom) << R"CSS(px; }
notebook.spook-tabs > header > tabs > tab { padding: )CSS" << (int)(10 * zoom) << R"CSS(px )CSS" << (int)(18 * zoom) << R"CSS(px; border-bottom-width: )CSS" << (int)(2 * zoom) << R"CSS(px; }
.spook-row { padding: )CSS" << (int)(4 * zoom) << R"CSS(px; }
.spook-badge { padding: )CSS" << (int)(2 * zoom) << R"CSS(px )CSS" << (int)(6 * zoom) << R"CSS(px; border-radius: )CSS" << (int)(4 * zoom) << R"CSS(px; font-size: )CSS" << (int)(9 * zoom) << R"CSS(px; }
.spook-vu { min-height: )CSS" << (int)(14 * zoom) << R"CSS(px; }
.spook-meter-tit { font-size: )CSS" << (int)(10 * zoom) << R"CSS(px; }
.spook-meter-tit.forte { font-size: )CSS" << (int)(11 * zoom) << R"CSS(px; }
.mixer-strip { min-width: )CSS" << (int)(92 * zoom) << R"CSS(px; }
.mixer-name-entry { min-width: )CSS" << (int)(70 * zoom) << R"CSS(px; }
.mixer-fader { min-height: )CSS" << (int)(130 * zoom) << R"CSS(px; min-width: )CSS" << (int)(32 * zoom) << R"CSS(px; }
.mixer-pan { min-width: )CSS" << (int)(78 * zoom) << R"CSS(px; }
)CSS";

	Glib::RefPtr<Gtk::CssProvider> provider = Gtk::CssProvider::create ();
	provider->load_from_data (css.str ());
	Gtk::StyleContext::add_provider_for_screen (Gdk::Screen::get_default (), provider,
	                                            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

void
install_theme ()
{
	apply_zoom_css (g_zoom_factor);
}



void
cls (Gtk::Widget& w, const char* c)
{
	w.get_style_context ()->add_class (c);
}

Gtk::Label*
label (std::string const& text, const char* c = nullptr)
{
	Gtk::Label* l = Gtk::manage (new Gtk::Label (text));
	l->set_xalign (0.0f);
	if (c) { cls (*l, c); }
	return l;
}

Gtk::Label*
strong (std::string const& text)
{
	return label (text, "spook-strong");
}

Gtk::Label*
dim (std::string const& text)
{
	Gtk::Label* l = label (text, "spook-dim");
	l->set_line_wrap (true);
	l->set_line_wrap_mode (Pango::WRAP_WORD);
	return l;
}

Gtk::Label*
card_title (std::string const& text)
{
	return label (text, "spook-card-title");
}

Gtk::Box*
box (Gtk::Orientation o, int spacing = 8, int margin = 0)
{
	Gtk::Box* b = Gtk::manage (new Gtk::Box (o, spacing));
	if (margin) {
		b->set_margin_top (margin);
		b->set_margin_bottom (margin);
		b->set_margin_start (margin);
		b->set_margin_end (margin);
	}
	return b;
}

Gtk::Box*
card (std::string const& titulo, int spacing = 8)
{
	Gtk::Box* c = box (Gtk::ORIENTATION_VERTICAL, spacing);
	cls (*c, "spook-card");
	if (!titulo.empty ()) { c->pack_start (*card_title (titulo), false, false, 0); }
	return c;
}

Gtk::ScrolledWindow*
scrolled (Gtk::Widget& child, Gtk::PolicyType h = Gtk::POLICY_AUTOMATIC)
{
	Gtk::ScrolledWindow* s = Gtk::manage (new Gtk::ScrolledWindow);
	s->add (child);
	s->set_vexpand (true);
	s->set_policy (h, Gtk::POLICY_AUTOMATIC);
	return s;
}

/* gtkmm3 nao tem get_first_child(): esvaziar e listar os filhos. */
void
clear (Gtk::Container& c)
{
	std::vector<Gtk::Widget*> kids = c.get_children ();
	for (size_t i = 0; i < kids.size (); ++i) { c.remove (*kids[i]); }
}

/* LED/chip de estado: 'on' | 'off' | 'warn' | 'err' */
Gtk::Label*
led (std::string const& text, const char* state = "off")
{
	Gtk::Label* l = Gtk::manage (new Gtk::Label (text));
	l->set_xalign (0.5f);
	cls (*l, "spook-led");
	cls (*l, state);
	return l;
}

void
set_led (Gtk::Label* l, const char* state, std::string const& text)
{
	if (!l) { return; }
	l->set_text (text);
	Glib::RefPtr<Gtk::StyleContext> sc = l->get_style_context ();
	sc->remove_class ("on");
	sc->remove_class ("off");
	sc->remove_class ("warn");
	sc->remove_class ("err");
	sc->add_class (state);
}

/* botão de transporte redondo com um glyph no meio */
Gtk::Button*
tbtn (std::string const& glyph, const char* variant = nullptr)
{
	Gtk::Button* b = Gtk::manage (new Gtk::Button ());
	Gtk::Label* g = Gtk::manage (new Gtk::Label (glyph));
	cls (*g, "spook-glyph");
	b->add (*g);
	cls (*b, "spook-tbtn");
	if (variant) { cls (*b, variant); }
	return b;
}

Gtk::Button*
push (std::string const& text, const char* variant = nullptr)
{
	Gtk::Button* b = Gtk::manage (new Gtk::Button (text));
	cls (*b, "spook-btn");
	if (variant) { cls (*b, variant); }
	return b;
}

Gtk::Entry*
entry (std::string const& placeholder = "")
{
	Gtk::Entry* e = Gtk::manage (new Gtk::Entry);
	cls (*e, "spook-entry");
	if (!placeholder.empty ()) { e->set_placeholder_text (placeholder); }
	return e;
}

Gtk::ComboBoxText*
combo ()
{
	Gtk::ComboBoxText* c = Gtk::manage (new Gtk::ComboBoxText);
	cls (*c, "spook-combo");
	return c;
}

/* readout estilo DAW: rótulo pequeno em cima, valor em destaque embaixo */
Gtk::Widget*
readout (std::string const& rotulo, Gtk::Label** valor_out, bool acento = false)
{
	Gtk::Box* outer = box (Gtk::ORIENTATION_VERTICAL, 0);
	cls (*outer, "spook-readout");
	if (acento) { cls (*outer, "acc"); }
	Gtk::Label* rl = label (rotulo, "rl");
	Gtk::Label* rv = label ("—", "rv");
	rv->set_ellipsize (Pango::ELLIPSIZE_END);
	rv->set_max_width_chars (14);
	outer->pack_start (*rl, false, false, 0);
	outer->pack_start (*rv, false, false, 0);
	if (valor_out) { *valor_out = rv; }
	return outer;
}

Gtk::Widget*
hsep ()
{
	Gtk::Separator* s = Gtk::manage (new Gtk::Separator (Gtk::ORIENTATION_HORIZONTAL));
	return s;
}

/* menu/barra de ferramentas: botão retangular pequeno (toolbar do Reaper) */
Gtk::Button*
tool (std::string const& text, const char* variant = nullptr)
{
	Gtk::Button* b = Gtk::manage (new Gtk::Button (text));
	cls (*b, "spook-tool");
	if (variant) { cls (*b, variant); }
	return b;
}

Gtk::ToggleButton*
tool_toggle (std::string const& text, const char* variant = nullptr)
{
	Gtk::ToggleButton* b = Gtk::manage (new Gtk::ToggleButton (text));
	cls (*b, "spook-tool");
	if (variant) { cls (*b, variant); }
	return b;
}

/* LCD do transporte: rótulo pequeno + dígitos grandes, com variante de cor */
Gtk::Widget*
lcd (std::string const& rotulo, Gtk::Label** valor_out, const char* variant = nullptr)
{
	Gtk::Box* outer = box (Gtk::ORIENTATION_VERTICAL, 0);
	cls (*outer, "spook-lcd");
	if (variant) { cls (*outer, variant); }
	Gtk::Label* rl = label (rotulo, "ll");
	Gtk::Label* rv = label ("—", "lv");
	outer->pack_start (*rl, false, false, 0);
	outer->pack_start (*rv, false, false, 0);
	if (valor_out) { *valor_out = rv; }
	return outer;
}

/* botãozinho de M / S / ● do mixer */
Gtk::ToggleButton*
ms (std::string const& text, const char* variant)
{
	Gtk::ToggleButton* b = Gtk::manage (new Gtk::ToggleButton (text));
	cls (*b, "spook-ms");
	cls (*b, variant);
	return b;
}

/* dB (-60..+6) -> 0..1 (o que o medidor desenha) */
double
db_to_unit (double db)
{
	if (db <= -60.0) { return 0.0; }
	if (db >= 0.0)   { return 1.0; }
	return (db + 60.0) / 60.0;
}

/* linha de medidor estilo DAW: rótulo · barra · valor */
Gtk::Widget*
meter_row (std::string const& rotulo, Gtk::LevelBar** bar_out, Gtk::Label** val_out)
{
	Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 10);
	Gtk::Label* l = label (rotulo, "spook-ruler");
	l->set_size_request (78, -1);
	row->pack_start (*l, false, false, 0);

	Gtk::LevelBar* b = Gtk::manage (new Gtk::LevelBar);
	b->set_min_value (0.0);
	b->set_max_value (100.0);
	b->set_value (0.0);
	b->set_hexpand (true);
	b->set_valign (Gtk::ALIGN_CENTER);
	row->pack_start (*b, true, true, 0);

	Gtk::Label* v = label ("0%", "spook-strip-val");
	v->set_size_request (78, -1);
	v->set_xalign (1.0f);
	row->pack_start (*v, false, false, 0);

	if (bar_out) { *bar_out = b; }
	if (val_out) { *val_out = v; }
	return row;
}

/* memoria do sistema: devolve o % usado e preenche "usado / total GiB". */
double
mem_load (std::string& texto)
{
	std::ifstream f ("/proc/meminfo");
	if (!f) { return 0.0; }
	std::string k, u;
	double total = 0, avail = 0;
	while (f >> k >> u) {
		if (k == "MemTotal:")      { total = std::atof (u.c_str ()); }
		else if (k == "MemAvailable:") { avail = std::atof (u.c_str ()); break; }
	}
	if (total <= 0.0) { return 0.0; }
	double used = total - avail;
	char buf[64];
	std::snprintf (buf, sizeof (buf), "%.1f / %.1f GiB",
	               used / 1048576.0, total / 1048576.0);
	texto = buf;
	return 100.0 * used / total;
}

/* carga de CPU do Arch (deltas de /proc/stat). Devolve 0..100. */
double
cpu_load (double& prev_total, double& prev_idle)
{
	std::ifstream f ("/proc/stat");
	if (!f) { return 0.0; }
	std::string cpu;
	double user = 0, nice = 0, sys = 0, idle = 0, iow = 0, irq = 0, sirq = 0;
	f >> cpu >> user >> nice >> sys >> idle >> iow >> irq >> sirq;
	double total = user + nice + sys + idle + iow + irq + sirq;
	if (prev_total <= 0.0) { prev_total = total; prev_idle = idle; return 0.0; }
	double dt = total - prev_total;
	double di = idle - prev_idle;
	prev_total = total;
	prev_idle  = idle;
	if (dt <= 0.0) { return 0.0; }
	double pct = 100.0 * (1.0 - di / dt);
	if (pct < 0.0) { pct = 0.0; }
	if (pct > 100.0) { pct = 100.0; }
	return pct;
}

/* minúsculas ASCII (definição mais abaixo, junto da aba SCARLETT): o
 * construtor usa para achar o backend default sem depender de caixa. */
std::string minusculas (std::string s);

} // namespace

/* ============================================================= construção */

MainWindow::MainWindow ()
{
	install_theme ();

	set_title ("SPECTER");
	/* Casa com StartupWMClass do .desktop: o compositor deixa de associar a
	 * janela ao launcher/ícone legado do Spook. */
	set_wmclass ("com.taylor.specter", "com.taylor.specter");
	set_icon_name ("com.taylor.specter");
	/* Ícone instalado também no tema hicolor; o caminho direto garante que a
	 * janela GTK o tenha mesmo antes de o cache do tema ser recarregado. */
	try { set_icon_from_file (exe_dir () + "/assets/specter-icon.png"); }
	catch (const Glib::Error&) { /* launcher ainda pode resolver pelo hicolor */ }
	set_default_size (1200, 700);
	cls (*this, "spook-window");

	_engine.reset (new Engine);
	std::string err;
	if (!_engine->init (locale_dir (), err)) {
		log_line ("[APP] FATAL: " + err);
	}
	_daw.reset (new Daw);

	Gtk::Box* root = box (Gtk::ORIENTATION_VERTICAL, 0);
	cls (*root, "spook-root");

	root->pack_start (*build_header (), false, false, 0);
	root->pack_start (*build_toolbar (), false, false, 0);
	root->pack_start (*build_transport (), false, false, 0);

	Gtk::Notebook* nb = Gtk::manage (new Gtk::Notebook);
	cls (*nb, "spook-tabs");
	_nb = nb;
	/* Cada página rola na vertical DENTRO do notebook. Sem isto a altura
	 * natural da página mais alta (Scarlett, ~850px) vira a altura mínima
	 * da janela e empurra o rodapé de status para fora da tela — as
	 * mensagens de erro ficavam invisíveis. propagate-natural-*=false é o
	 * que impede o ScrolledWindow de repassar a altura/largura natural do
	 * filho como tamanho mínimo (os scrollers internos das páginas —
	 * tiras do mixer, canvas do Arranjo — continuam cuidando do resto). */
	auto wrap_page = [] (Gtk::Widget* page) -> Gtk::Widget* {
		Gtk::ScrolledWindow* sw = Gtk::manage (new Gtk::ScrolledWindow);
		sw->set_policy (Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
		sw->set_property ("propagate-natural-height", false);
		sw->set_property ("propagate-natural-width", false);
		sw->add (*page);
		return sw;
	};
	nb->set_scrollable (true);
	nb->append_page (*wrap_page (build_arrange_tab ()),  *label (" ARRANJO "));
	nb->append_page (*wrap_page (build_mixer_tab ()),    *label (" MIXER "));
	nb->append_page (*wrap_page (build_voice_tab ()),    *label (" VOZ "));
	nb->append_page (*wrap_page (build_fx_tab ()),       *label (" FX "));
	nb->append_page (*wrap_page (build_master_tab ()),   *label (" MASTER "));
	nb->append_page (*wrap_page (build_session_tab ()),  *label (" PROJETO "));
	nb->append_page (*wrap_page (build_actions_tab ()),  *label (" AÇÕES "));
	nb->append_page (*wrap_page (build_engine_tab ()),   *label (" ENGINE "));
	nb->append_page (*wrap_page (build_scarlett_tab ()), *label (" SCARLETT "));
	nb->append_page (*wrap_page (build_plugins_tab ()),  *label (" PLUGINS "));
	nb->append_page (*wrap_page (build_log_tab ()),      *label (" LOG "));
	nb->set_current_page (kTabMixer);
	root->pack_start (*nb, true, true, 0);

	root->pack_start (*build_statusbar (), false, false, 0);
	add (*root);

	/* Só agora, com TODA a árvore construída (inclusive o rodapé), é seguro
	 * ouvir a troca de aba: o Gtk::Notebook emite "switch-page" já durante o
	 * append_page(), e o handler mexe em widgets que ainda não existiriam. */
	_sig_page = nb->signal_switch_page ().connect (sigc::mem_fun (*this, &MainWindow::on_switch_page));
	/* atalhos de teclado (estilo Reaper): espaço=play/stop, R=rec, L=loop,
	 * M=marcador, Ctrl+Z/Ctrl+Y, Ctrl+S. Só valem fora de campos de texto. */
	signal_key_press_event ().connect (sigc::mem_fun (*this, &MainWindow::on_key_press), false);

	/* Fechar com alterações não salvas pergunta antes (Salvar / Não salvar /
	 * Cancelar). Sem isto, fechar a janela perdia o trabalho em silêncio —
	 * não havia autosave nem aviso. Retornar true impede o fechamento. */
	signal_delete_event ().connect ([this] (GdkEventAny*) -> bool {
		if (!_engine->session_open () || !_daw->session_dirty ()) { return false; }
		Gtk::MessageDialog d (*this, "Há alterações não salvas na sessão \"" + _engine->session_name () + "\".\n\nFechar sem salvar?", false, Gtk::MESSAGE_QUESTION, Gtk::BUTTONS_NONE, true);
		d.set_title ("SPECTER — alterações não salvas");
		d.add_button ("Cancelar", Gtk::RESPONSE_CANCEL);
		d.add_button ("Não salvar", Gtk::RESPONSE_NO);
		d.add_button ("Salvar", Gtk::RESPONSE_YES);
		const int r = d.run ();
		if (r == Gtk::RESPONSE_CANCEL) { return true; }
		if (r == Gtk::RESPONSE_YES) {
			std::string err;
			if (!_daw->save (err)) { set_status (err, true); return true; }
		}
		return false;
	});

	/* backends (o Dummy entra por último; ver core/engine.cc) */
	std::vector<std::string> bs = _engine->available_backends ();
	for (size_t i = 0; i < bs.size (); ++i) { _backend_combo->append (bs[i]); }

	/* Default = "JACK/Pipewire": som de verdade (grava e reproduz). O "None
	 * (Dummy)" fica só de reserva — com ele o motor processa silêncio sem
	 * abrir dispositivo de som, então tudo que for gravado sai mudo (-91
	 * dB) e a reprodução também. O combo nascia fixo no Dummy ("modo
	 * seguro") e era o bug do "gravei e não ouvi nada". */
	{
		Glib::RefPtr<Gtk::TreeModel> m = _backend_combo->get_model ();
		int idx = 0, achou = -1;
		if (m) {
			Gtk::TreeModel::Children kids = m->children ();
			for (Gtk::TreeModel::iterator it = kids.begin (); it != kids.end (); ++it, ++idx) {
				Glib::ustring txt;
				it->get_value (0, txt);
				const std::string l = minusculas (txt.raw ());
				if (l.find ("jack") != std::string::npos || l.find ("pipewire") != std::string::npos) {
					achou = idx;
					break;
				}
			}
		}
		if (achou >= 0) { _backend_combo->set_active (achou); }
		else            { _backend_combo->set_active_text ("None (Dummy)"); } /* modo seguro: nao toca som */
	}

	_sess_dir->set_text (default_session_dir ());

	if (_eng_cards) { _eng_cards->set_text (std::to_string ((long) AlsaMixer::cards ().size ())); }

	refresh_device_cards ();

	_plugins_done.connect (sigc::mem_fun (*this, &MainWindow::on_plugins_scanned));

	sync_daw ();
	refresh_transport ();

	/* Depuracao: escolher a aba inicial (SPOOK_TAB=0..10). Serve para tirar
	 * capturas headless de cada aba sem precisar clicar. Precisa esperar o
	 * show_all() (feito pelo main.cc depois do construtor): o Gtk::Notebook
	 * recusa trocar para uma pagina que ainda nao esta visivel. */
	if (const char* t = std::getenv ("SPOOK_TAB")) {
		int n = std::atoi (t);
		Glib::signal_idle ().connect_once ([this, n] () {
			if (n >= 0 && n < (int) _nb->get_n_pages ()) { _nb->set_current_page (n); }
		});
	}

	update_engine_visuals ();
	_tick = Glib::signal_timeout ().connect (sigc::mem_fun (*this, &MainWindow::on_tick), 500);
}

MainWindow::~MainWindow ()
{
	/* ANTES de qualquer membro morrer: o dispose do notebook emite
	 * switch-page e o handler leria _engine/_daw já destruídos. */
	_sig_page.disconnect ();
	_tick.disconnect ();
	_meter_tick.disconnect ();
	if (_piano_window) { delete _piano_window; _piano_window = nullptr; }
	if (_scan_thread.joinable ()) { _scan_thread.join (); }
}

std::string
MainWindow::default_session_dir () const
{
	const char* home = std::getenv ("HOME");
	std::string h = home ? home : "/tmp";
	return h + "/spook-audio-sessions/sessao";
}

void
MainWindow::set_status (std::string const& s, bool error)
{
	if (!_status) { return; }   /* pode ser chamado antes do rodapé existir */
	_status->set_text (s);
	if (error) { cls (*_status, "error"); }
	else       { _status->get_style_context ()->remove_class ("error"); }
}

void
MainWindow::update_engine_visuals ()
{
	const bool run  = _engine->engine_running ();
	const bool sess = _engine->session_open ();
	const std::string be = run ? _engine->backend_name () : std::string ("—");
	const std::string sr = run ? std::to_string ((long) _engine->sample_rate ()) + " Hz" : "—";

	set_led (_led_engine, run ? "on" : "off", run ? "ENGINE" : "ENGINE");
	set_led (_led_session, sess ? "on" : "off", "SESSION");
	set_led (_led_mixer, _mixer && _mixer->is_open () ? "on" : "off", "HW");

	if (_head_sr) { _head_sr->set_text (sr); }
	if (_tr_backend) { _tr_backend->set_text (be); }
	if (_tr_sr) { _tr_sr->set_text (sr); }
	if (_tr_session) {
		_tr_session->set_text (sess ? _engine->session_name () : std::string ("—"));
	}
	if (_btn_start) { _btn_start->set_sensitive (!run); }
	if (_btn_stop2) { _btn_stop2->set_sensitive (run); }

	/* transporte: só faz sentido com motor no ar (o Session exige motor) */
	const bool tr = run && sess;
	if (_tn_play)  { _tn_play->set_sensitive (tr); }
	if (_tn_stop)  { _tn_stop->set_sensitive (tr); }
	if (_tn_rec)   { _tn_rec->set_sensitive (tr); }
	if (_tn_start) { _tn_start->set_sensitive (tr); }
	if (_tn_end)   { _tn_end->set_sensitive (tr); }
	if (_tn_rew)   { _tn_rew->set_sensitive (tr); }
	if (_tn_panic) { _tn_panic->set_sensitive (tr); }

	if (_eng_led_init) { set_led (_eng_led_init, _engine->initialised () ? "on" : "off", "CORE"); }
	if (_eng_led_back) { set_led (_eng_led_back, run ? "on" : "off", "BACKEND"); }
	if (_eng_led_run)  { set_led (_eng_led_run, run ? "on" : "off", "MOTOR"); }
}

/* Liga/desliga a camada DAW junto com a sessão: sem sessão não há transporte. */
void
MainWindow::sync_daw ()
{
	_daw->attach (_engine->session ());
	/* O motor NÃO cria o bus master sozinho (é o GUI que chama
	 * Session::add_master_bus) — sem master não há soma nem o canal master
	 * no mixer. Idempotente. */
	_daw->ensure_master_bus ();
}

/* ---------------------------------------------------------------- TOOLBAR */

Gtk::Widget*
MainWindow::build_toolbar ()
{
	Gtk::Box* t = box (Gtk::ORIENTATION_HORIZONTAL, 4);
	cls (*t, "spook-toolbar");

	Gtk::Button* b;

	b = tool ("+ TRILHA", "accent");
	b->set_tooltip_text ("nova trilha de áudio (aba SESSÃO)");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_track_new));
	t->pack_start (*b, false, false, 0);

	b = tool ("+ MIDI");
	b->set_tooltip_text ("nova trilha MIDI");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_track_new_midi));
	t->pack_start (*b, false, false, 0);

	b = tool ("METAL");
	b->set_tooltip_text ("template metal: cria trilhas e cadeias (item 17)");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_template_metal));
	t->pack_start (*b, false, false, 0);

	t->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);

	b = tool ("MARCADOR");
	b->set_tooltip_text ("inserir marcador no cursor");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_marker_add));
	t->pack_start (*b, false, false, 0);

	_tb_loop = tool_toggle ("LOOP");
	_tb_loop->set_tooltip_text ("região de loop (4 compassos a partir do cursor)");
	_tb_loop->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_loop));
	t->pack_start (*_tb_loop, false, false, 0);

	_tb_click = tool_toggle ("CLICK");
	_tb_click->set_tooltip_text ("metrônomo (só audível com um backend real)");
	_tb_click->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_click));
	t->pack_start (*_tb_click, false, false, 0);

	t->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);

	b = tool ("DESFAZER");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_undo));
	t->pack_start (*b, false, false, 0);

	b = tool ("REFAZER");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_redo));
	t->pack_start (*b, false, false, 0);

	b = tool ("SALVAR", "accent");
	b->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_save));
	t->pack_start (*b, false, false, 0);

	t->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);

	Gtk::Label* sp = Gtk::manage (new Gtk::Label (""));
	t->pack_start (*sp, true, true, 0);

	_tr_state = label ("STOPPED", "spook-led");
	t->pack_start (*_tr_state, false, false, 0);

	return t;
}

/* ------------------------------------------------------------------ HEADER */

Gtk::Widget*
MainWindow::build_header ()
{
	Gtk::Box* h = box (Gtk::ORIENTATION_HORIZONTAL, 12);
	cls (*h, "spook-header");

	Gtk::Label* logo = label ("◆", "spook-logo");
	h->pack_start (*logo, false, false, 0);

	Gtk::Box* tit = box (Gtk::ORIENTATION_VERTICAL, 0);
	tit->pack_start (*label ("SPECTER", "spook-title"), false, false, 0);
	tit->pack_start (*label ("SPECTER CORE · ALSA · PIPEWIRE · JACK", "spook-sub"), false, false, 0);
	h->pack_start (*tit, false, false, 0);

	Gtk::Label* spacer = Gtk::manage (new Gtk::Label (""));
	h->pack_start (*spacer, true, true, 0);

	_led_engine  = led ("ENGINE", "off");
	_led_session = led ("SESSION", "off");
	_led_mixer   = led ("HW", "off");   /* cartão de hardware aberto (não é o mixer da DAW) */
	h->pack_start (*_led_engine, false, false, 0);
	h->pack_start (*_led_session, false, false, 0);
	h->pack_start (*_led_mixer, false, false, 0);

	Gtk::Box* srbox = box (Gtk::ORIENTATION_VERTICAL, 0);
	srbox->set_halign (Gtk::ALIGN_END);
	srbox->pack_start (*label ("SAMPLE RATE", "spook-ruler"), false, false, 0);
	_head_sr = label ("—", "spook-clock");
	srbox->pack_start (*_head_sr, false, false, 0);
	h->pack_start (*srbox, false, false, 0);

	/* ---- ZOOM CONTROL ---- */
	h->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);
	Gtk::Box* zoom_box = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	zoom_box->pack_start (*label ("ZOOM", "spook-ruler"), false, false, 0);
	_zoom_spin = Gtk::manage (new Gtk::SpinButton (Gtk::Adjustment::create (1.0, 0.7, 2.5, 0.1, 0.5, 0.0), 0.1, 1));
	_zoom_spin->set_numeric (true);
	_zoom_spin->set_size_request (70, -1);
	_zoom_spin->set_tooltip_text ("Escala global da UI (0.7x - 2.5x)");
	_zoom_spin->signal_value_changed ().connect ([this] () {
		g_zoom_factor = _zoom_spin->get_value ();
		apply_zoom_css (g_zoom_factor);
	});
	zoom_box->pack_start (*_zoom_spin, false, false, 0);
	Gtk::Button* btn_zoom_reset = tool ("⟲", nullptr);
	btn_zoom_reset->set_tooltip_text ("Reset zoom (1.0x)");
	btn_zoom_reset->signal_clicked ().connect ([this] () {
		g_zoom_factor = 1.0;
		if (_zoom_spin) _zoom_spin->set_value (1.0);
		apply_zoom_css (1.0);
	});
	zoom_box->pack_start (*btn_zoom_reset, false, false, 0);
	h->pack_start (*zoom_box, false, false, 0);

	return h;
}

/* --------------------------------------------------------------- TRANSPORT */

Gtk::Widget*
MainWindow::build_transport ()
{
	Gtk::Box* t = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	cls (*t, "spook-transport");

	/* motor (libardour) — o resto do transporte só vive depois disto */
	Gtk::Box* motor = box (Gtk::ORIENTATION_HORIZONTAL, 4);
	_tn_motor = tool ("MOTOR ▶", "accent");
	_tn_motor->set_tooltip_text ("sobe/derruba o motor (backend escolhido na aba ENGINE)");
	_tn_motor->signal_clicked ().connect ([this] () {
		if (_engine->engine_running ()) { on_stop (); } else { on_start (); }
	});
	motor->pack_start (*_tn_motor, false, false, 0);
	t->pack_start (*motor, false, false, 0);

	t->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);

	/* cluster de transporte */
	Gtk::Box* cluster = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	_tn_start = tbtn ("|◀");
	_tn_start->set_tooltip_text ("voltar ao início");
	_tn_rew = tbtn ("◀◀");
	_tn_rew->set_tooltip_text ("rebobinar");
	_tn_play = tbtn ("▶", "play");
	_tn_play->set_tooltip_text ("tocar / pausar (espaço)");
	_tn_stop = tbtn ("■", "stop");
	_tn_stop->set_tooltip_text ("parar");
	_tn_rec = tbtn ("●", "rec");
	_tn_rec->set_tooltip_text ("armar gravação (R)");
	_tn_end = tbtn ("▶|");
	_tn_end->set_tooltip_text ("ir ao fim");
	_tn_panic = tbtn ("⊘", "panic");
	_tn_panic->set_tooltip_text ("pânico: corta todas as notas MIDI (não é o motor — o motor é o MOTOR)");

	_tn_start->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_transport_start));
	_tn_rew->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_rewind));
	_tn_play->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_transport_play));
	_tn_stop->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_transport_stop));
	_tn_rec->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_transport_rec));
	_tn_end->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_transport_end));
	_tn_panic->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_panic));

	cluster->pack_start (*_tn_start, false, false, 0);
	cluster->pack_start (*_tn_rew, false, false, 0);
	cluster->pack_start (*_tn_play, false, false, 0);
	cluster->pack_start (*_tn_stop, false, false, 0);
	cluster->pack_start (*_tn_rec, false, false, 0);
	cluster->pack_start (*_tn_end, false, false, 0);
	cluster->pack_start (*_tn_panic, false, false, 0);
	t->pack_start (*cluster, false, false, 0);

	t->pack_start (*label ("│", "spook-tool-sep"), false, false, 0);

	/* LCD do transporte: barras | tempo | amostras */
	t->pack_start (*lcd ("BARRAS·BATIDAS", &_lcd_bars, "acc"), false, false, 0);
	t->pack_start (*lcd ("TEMPO", &_lcd_time), false, false, 0);
	t->pack_start (*lcd ("AMOSTRAS", &_lcd_samples), false, false, 0);

	/* BPM + fórmula de compasso (o tempo do motor é o do mapa da sessão) */
	Gtk::Box* tempo = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	cls (*tempo, "spook-lcd");
	Gtk::Label* bl = label ("BPM", "ll");
	_bpm_spin = Gtk::manage (new Gtk::SpinButton (Gtk::Adjustment::create (120.0, 20.0, 300.0, 1.0, 10.0, 0.0), 1.0, 1));
	_bpm_spin->set_numeric (true);
	_bpm_spin->set_value (120.0);
	_bpm_spin->set_size_request (74, -1);
	_bpm_spin->signal_value_changed ().connect (sigc::mem_fun (*this, &MainWindow::on_bpm_apply));
	tempo->pack_start (*bl, false, false, 0);
	tempo->pack_start (*_bpm_spin, false, false, 0);
	_sig_label = label ("4/4", "lv");
	_sig_label->set_tooltip_text ("fórmula de compasso do mapa de tempo");
	tempo->pack_start (*_sig_label, false, false, 0);
	t->pack_start (*tempo, false, false, 0);

	Gtk::Label* spacer = Gtk::manage (new Gtk::Label (""));
	t->pack_start (*spacer, true, true, 0);

	t->pack_start (*readout ("BACKEND", &_tr_backend, true), false, false, 0);
	t->pack_start (*readout ("SAMPLE RATE", &_tr_sr), false, false, 0);
	t->pack_start (*readout ("SESSÃO", &_tr_session), false, false, 0);

	/* medidor de CPU (dado real de /proc/stat) */
	Gtk::Box* cpu = box (Gtk::ORIENTATION_VERTICAL, 2);
	cpu->set_size_request (100, -1);
	cpu->pack_start (*label ("CPU ARCH", "spook-ruler"), false, false, 0);
	_cpu_bar = Gtk::manage (new Gtk::LevelBar);
	_cpu_bar->set_min_value (0.0);
	_cpu_bar->set_max_value (100.0);
	_cpu_bar->set_value (0.0);
	_cpu_label = label ("0%", "spook-strip-val");
	cpu->pack_start (*_cpu_bar, false, false, 0);
	cpu->pack_start (*_cpu_label, false, false, 0);
	t->pack_start (*cpu, false, false, 0);

	return t;
}

/* ======================================================== MEDIDOR VU (cairo)
 *
 * O Gtk::LevelBar não pinta por faixa de valor (verde/amarelo/vermelho), então o
 * medidor é desenhado à mão — como numa DAW. Duas colunas (L/R) com as zonas
 * -60..-18 dB verde, -18..-6 amarelo e -6..0 vermelho, mais o pico (hold) que cai
 * devagar. Clique no medidor zera o hold.
 */

namespace {

void
pinta_zonas (Cairo::RefPtr<Cairo::Context> const& cr, double x, double w, double h,
             double de, double ate, double v, double r, double g, double b)
{
	if (v <= de) { return; }
	const double topo = (v < ate) ? v : ate;
	const double y0 = h * (1.0 - topo);
	const double y1 = h * (1.0 - de);
	cr->set_source_rgb (r, g, b);
	cr->rectangle (x, y0, w, y1 - y0);
	cr->fill ();
}

} // namespace

/* "L37" / "C" / "R37" a partir do valor cru e do alcance REAL do controle de
 * pan (o panner mono do motor vai de 0 a 1 com centro em 0,5; o estéreo, de
 * -1 a 1). Normaliza pelo centro — sem isso o centro do panner mono sai "R50". */
std::string
pan_txt (double pan, double lo, double hi)
{
	const double c    = (lo + hi) * 0.5;
	const double meia = (hi - lo) * 0.5;
	if (meia <= 0.0) { return "C"; }
	const double n = (pan - c) / meia;
	char b[16];
	if (n < -0.02)     { std::snprintf (b, sizeof (b), "L%d", (int) (-n * 100.0)); }
	else if (n > 0.02) { std::snprintf (b, sizeof (b), "R%d", (int) ( n * 100.0)); }
	else               { return std::string ("C"); }
	return std::string (b);
}

/* só escreve se mudou: set_text/set_label idêntico a cada tick faz o GTK pedir
 * relayout sem necessidade (o transporte é atualizado 2x por segundo). */
void
txt (Gtk::Label* l, std::string const& s)
{
	if (l && l->get_text () != s) { l->set_text (s); }
}

void
txt (Gtk::Button* b, std::string const& s)
{
	if (b && b->get_label () != s) { b->set_label (s); }
}

class VuMeter : public Gtk::DrawingArea {  public:
	VuMeter ()
	{
		set_size_request (10, -1);
		set_vexpand (true);
		add_events (Gdk::BUTTON_PRESS_MASK);
		signal_button_press_event ().connect ([this] (GdkEventButton*) { reset_hold (); return true; });
	}

	void set_levels (float l, float r)
	{
		_db[0] = l; _db[1] = r;
		for (int c = 0; c < 2; ++c) {
			if (_db[c] > _hold[c]) { _hold[c] = _db[c]; }
			else                   { _hold[c] -= 0.7f; }
		}
		queue_draw ();
	}

	void reset_hold () { _hold[0] = _hold[1] = -120.0f; queue_draw (); }

  protected:
	bool on_draw (Cairo::RefPtr<Cairo::Context> const& cr) override
	{
		const Gtk::Allocation a = get_allocation ();
		const double w = (double) a.get_width ();
		const double h = (double) a.get_height ();
		if (w < 2.0 || h < 2.0) { return true; }

		cr->set_source_rgb (0.016, 0.024, 0.033);
		cr->rectangle (0, 0, w, h);
		cr->fill ();

		const double gap = 2.0;
		const double cw  = (w - gap) / 2.0;

		for (int c = 0; c < 2; ++c) {
			const double x = (double) c * (cw + gap);
			const double v = unit (_db[c]);
			pinta_zonas (cr, x, cw, h, 0.00, 0.70, v, 0.145, 0.878, 0.541); /* verde   -60..-18 */
			pinta_zonas (cr, x, cw, h, 0.70, 0.90, v, 1.000, 0.831, 0.000); /* amarelo -18..-6  */
			pinta_zonas (cr, x, cw, h, 0.90, 1.00, v, 1.000, 0.333, 0.400); /* vermelho -6..0   */

			/* réguas de escala */
			cr->set_source_rgba (0.0, 0.0, 0.0, 0.42);
			for (int m = 1; m < 5; ++m) {
				cr->rectangle (x, h * (double) m / 5.0, cw, 1.0);
			}
			cr->fill ();

			/* pico (hold) */
			const double hv = unit (_hold[c]);
			if (hv > 0.0) {
				cr->set_source_rgb (0.85, 0.92, 1.0);
				cr->rectangle (x, h * (1.0 - hv) - 1.0, cw, 2.0);
				cr->fill ();
			}
		}
		return true;
	}

  private:
	static double unit (float db)
	{
		if (db <= -60.0f) { return 0.0; }
		if (db >= 0.0f)   { return 1.0; }
		return ((double) db + 60.0) / 60.0;
	}

	float _db[2]   = { -120.0f, -120.0f };
	float _hold[2] = { -120.0f, -120.0f };
};

/* ==================================================================== MIXER */

Gtk::Widget*
MainWindow::build_mixer_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);

	Gtk::Box* head = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	head->pack_start (*strong ("MIXER"), false, false, 0);
	_mixer_info = dim ("0 tiras");
	head->pack_start (*_mixer_info, false, false, 0);

	Gtk::Button* b1 = tool ("LIMPAR SOLO");
	b1->set_tooltip_text ("desliga todos os solos (o \"clear solos\" do Reaper)");
	b1->signal_clicked ().connect ([this] () { if (_daw->attached ()) { _daw->clear_solo (); refresh_mixer (); } });
	head->pack_start (*b1, false, false, 0);

	Gtk::Button* b2 = tool ("ARMAR TODAS");
	b2->set_tooltip_text ("arma gravação em todas as trilhas");
	b2->signal_clicked ().connect ([this] () { if (_daw->attached ()) { _daw->arm_all (true); refresh_mixer (); } });
	head->pack_start (*b2, false, false, 0);

	Gtk::Button* b3 = tool ("DESARMAR");
	b3->set_tooltip_text ("desarma todas as trilhas");
	b3->signal_clicked ().connect ([this] () { if (_daw->attached ()) { _daw->arm_all (false); refresh_mixer (); } });
	head->pack_start (*b3, false, false, 0);

	Gtk::Button* b4 = tool ("ZERAR GANHOS");
	b4->set_tooltip_text ("devolve todos os faders para 0 dB");
	b4->signal_clicked ().connect ([this] () {
		if (!_daw->attached ()) { return; }
		std::vector<RouteStrip> ss = _daw->strips ();
		std::string err;
		for (size_t i = 0; i < ss.size (); ++i) { _daw->set_gain ((int) i, 0.0, err); }
		refresh_mixer ();
	});
	head->pack_start (*b4, false, false, 0);

	/* Item 16: botão A/B — alterna entre cadeia processada e referência (bypass). */
	Gtk::Button* ab = tool ("A/B");
	ab->set_tooltip_text ("alterna entre cadeia processada (A) e referência/bypass (B)");
	ab->signal_clicked ().connect ([this, ab] () {
		if (!_daw->attached ()) { return; }
		std::string err;
		_ab_active = !_ab_active;
		if (_ab_active) {
			/* Bypass global: desativa todos os plugins das trilhas */
			std::vector<RouteStrip> ss = _daw->strips ();
			for (size_t i = 0; i < ss.size (); ++i) {
				std::vector<fx::Slot> chain = fx::list (_engine->session (), ss[i].name);
				for (size_t j = 0; j < chain.size (); ++j) {
					fx::bypass (_engine->session (), ss[i].name, (unsigned) j, false);
				}
			}
			ab->set_label ("B (ref)");
			if (_mixer_state) { _mixer_state->set_text ("referência (bypass global)"); }
		} else {
			std::vector<RouteStrip> ss = _daw->strips ();
			for (size_t i = 0; i < ss.size (); ++i) {
				std::vector<fx::Slot> chain = fx::list (_engine->session (), ss[i].name);
				for (size_t j = 0; j < chain.size (); ++j) {
					fx::bypass (_engine->session (), ss[i].name, (unsigned) j, true);
				}
			}
			ab->set_label ("A (proc)");
			if (_mixer_state) { _mixer_state->set_text ("cadeia processada"); }
		}
		refresh_mixer ();
	});
	head->pack_start (*ab, false, false, 0);

	Gtk::Button* mast_btn = tool ("MASTER / EXPORT →");
	mast_btn->set_tooltip_text ("abrir aba MASTER para medição final e exportação");
	mast_btn->signal_clicked ().connect ([this] () {
		if (_nb) { _nb->set_current_page (kTabMaster); }
	});
	head->pack_start (*mast_btn, false, false, 0);

	Gtk::Label* sp = Gtk::manage (new Gtk::Label (""));
	head->pack_start (*sp, true, true, 0);
	b->pack_start (*head, false, false, 0);

	_mixer_state = dim ("abra uma sessão (aba PROJETO) para o mixer aparecer.");
	b->pack_start (*_mixer_state, false, false, 0);

	_mixer_box = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	_mixer_box->set_valign (Gtk::ALIGN_FILL);
	_mixer_box->set_hexpand (false);

	Gtk::ScrolledWindow* sc = Gtk::manage (new Gtk::ScrolledWindow);
	sc->add (*_mixer_box);
	sc->set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
	sc->set_hexpand (true);
	sc->set_vexpand (true);
	b->pack_start (*sc, true, true, 0);

	return b;
}

void
MainWindow::refresh_mixer ()
{
	if (!_mixer_box) { return; }

	if (!_daw->attached ()) {
		if (_mixer_sig != "!none") {
			_mixer_sig = "!none";
			_mixer_updating = true;
			_strip_ui.clear ();
			clear (*_mixer_box);
			Gtk::Label* e = label ("(sem sessão — abra uma em SESSÃO)", "spook-empty");
			e->set_margin_top (8);
			_mixer_box->pack_start (*e, false, false, 0);
			_mixer_box->show_all ();
			_mixer_updating = false;
		}
		if (_mixer_info)  { _mixer_info->set_text ("0 tiras"); }
		if (_mixer_state) { _mixer_state->set_text ("abra uma sessão (aba PROJETO) para o mixer aparecer."); }
		return;
	}

	const std::vector<RouteStrip> ss = _daw->strips ();

	/* a lista só é remontada quando muda (nome/tipo/ordem) — senão o fader
	 * perderia o arrasto a cada tick */
	std::string sig;
	for (size_t i = 0; i < ss.size (); ++i) {
		sig += ss[i].name;
		sig += ss[i].is_master ? "#" : ".";
		sig += ss[i].is_midi ? "i" : "a";
		for (auto const& plugin : ss[i].plugins) {
			sig += "<";
			sig += plugin;
			sig += ">";
		}
		sig += "{";
		sig += std::to_string (ss[i].sends.size ());
		sig += "}";
		sig += "|";
	}

	if (sig != _mixer_sig) {
		_mixer_sig = sig;
		_mixer_updating = true;
		clear (*_mixer_box);
		_strip_ui.clear ();
		_strip_ui.reserve (ss.size ());
		if (_mixer_state) { _mixer_state->set_text (""); }

		for (size_t i = 0; i < ss.size (); ++i) {
			const RouteStrip& m = ss[i];

			Gtk::Box* strip = box (Gtk::ORIENTATION_VERTICAL, 3);
			cls (*strip, "mixer-strip");
			if (m.is_master) { cls (*strip, "master"); }
			if (m.armed)     { cls (*strip, "armed"); }
			strip->set_size_request (92, -1);
			strip->set_valign (Gtk::ALIGN_FILL);

			/* Nome é um Track Header editável, como Logic/Studio One: clique e
			 * digite; Enter ou perder foco confirma. O master fica só leitura. */
			Gtk::Box* title = box (Gtk::ORIENTATION_HORIZONTAL, 3);
			Gtk::Entry* nm = entry ();
			cls (*nm, "mixer-name-entry");
			nm->set_text (m.name);
			nm->set_alignment (0.5f);
			nm->set_width_chars (8);
			nm->set_hexpand (true);
			nm->set_tooltip_text (m.is_master ? "canal master" : "clique para renomear · Enter confirma");
			nm->set_editable (!m.is_master);
			title->pack_start (*nm, true, true, 0);
			if (!m.is_master) {
				Gdk::RGBA c;
				const unsigned int rgba = m.color ? m.color : 0x34e1e1ffu;
				c.set_rgba (((rgba >> 24) & 255) / 255.0, ((rgba >> 16) & 255) / 255.0,
				            ((rgba >> 8) & 255) / 255.0, (rgba & 255) / 255.0);
				Gtk::ColorButton* cor = Gtk::manage (new Gtk::ColorButton (c));
				cls (*cor, "track-color");
				cor->set_tooltip_text ("cor da trilha (metadado salvo na sessão)");
				cor->signal_color_set ().connect ([this, i, cor] () { on_route_color ((int) i, cor->get_rgba ()); });
				title->pack_start (*cor, false, false, 0);
			}
			strip->pack_start (*title, false, false, 0);

			Gtk::Label* bd = label (m.is_master ? "MASTER" : (m.is_midi ? "MIDI" : "AUDIO"), "mixer-badge");
			if (m.is_master) { cls (*bd, "master"); }
			else if (m.is_midi) { cls (*bd, "midi"); }
			bd->set_xalign (0.5f);
			strip->pack_start (*bd, false, false, 0);

			/* efeitos (inserts compactos + acesso não-modal ao painel FX) */
			Gtk::Button* bfx = Gtk::manage (new Gtk::Button (
				m.plugins.empty () ? std::string ("+ FX")
				                   : "+ FX · " + std::to_string (m.plugins.size ())));
			if (m.plugins.empty ()) {
				bfx->set_tooltip_text ("adicionar e ajustar efeitos deste canal (abre aba FX)");
			} else {
				std::string tip;
				for (size_t pi = 0; pi < m.plugins.size (); ++pi) {
					if (pi) { tip += "\n"; }
					tip += m.plugins[pi];
				}
				bfx->set_tooltip_text (tip + "\n\nclique para abrir o rack de efeitos na aba FX");
			}
			const std::string canal = m.name;
			bfx->signal_clicked ().connect ([this, canal] () {
				open_fx_panel (canal, -1, false);
			});
			strip->pack_start (*bfx, false, false, 0);

			if (!m.plugins.empty ()) {
				Gtk::Box* ins_box = box (Gtk::ORIENTATION_VERTICAL, 2);
				const size_t lim = std::min<size_t> (m.plugins.size (), 3);
				for (size_t pi = 0; pi < lim; ++pi) {
					std::string lbl = m.plugins[pi];
					if (lbl.size () > 13) { lbl = lbl.substr (0, 12) + "…"; }
					Gtk::Button* pb = Gtk::manage (new Gtk::Button (lbl));
					cls (*pb, "spook-go");
					pb->set_tooltip_text (m.plugins[pi] + " — clique para regular na aba FX");
					pb->signal_clicked ().connect ([this, canal, pi] () {
						open_fx_panel (canal, (int) pi, false);
					});
					ins_box->pack_start (*pb, false, false, 0);
				}
				if (m.plugins.size () > lim) {
					Gtk::Label* more = label ("+" + std::to_string (m.plugins.size () - lim) + " mais", "spook-dim");
					more->set_xalign (0.5f);
					ins_box->pack_start (*more, false, false, 0);
				}
				strip->pack_start (*ins_box, false, false, 0);
			}

			Gtk::Label* sndl = label (m.sends.empty () ? std::string ("sem sends")
			                                           : std::to_string (m.sends.size ()) + " send(s)", "mixer-pan");
			sndl->set_xalign (0.5f);
			if (!m.sends.empty ()) {
				std::string stip;
				for (size_t si = 0; si < m.sends.size (); ++si) {
					if (si) { stip += "\n"; }
					stip += m.sends[si];
				}
				sndl->set_tooltip_text (stip);
			} else {
				sndl->set_tooltip_text ("nenhum send auxiliar — configure na aba FX");
			}
			strip->pack_start (*sndl, false, false, 0);

			/* entrada física (só trilha de áudio) + monitoração */
			Gtk::ComboBoxText* inp = nullptr;
			Gtk::Button* mon = nullptr;
			if (m.is_track && !m.is_midi) {
				Gtk::Label* il = label ("ENTRADA", "spook-hint");
				il->set_xalign (0.5f);
				strip->pack_start (*il, false, false, 0);
				inp = Gtk::manage (new Gtk::ComboBoxText);
				inp->set_tooltip_text ("entrada física desta trilha (1ª porta; canais seguintes seguem em ordem)");
				inp->append ("(sem entrada)");
				const std::vector<std::string> phys = _daw->physical_audio_inputs ();
				int active_in = 0;
				for (size_t pi = 0; pi < phys.size (); ++pi) {
					std::string shortn = phys[pi];
					const size_t colon = shortn.rfind (':');
					if (colon != std::string::npos && colon + 1 < shortn.size ()) { shortn = shortn.substr (colon + 1); }
					inp->append (shortn);
					if (!m.input_first.empty () && phys[pi] == m.input_first) { active_in = (int) pi + 1; }
				}
				inp->set_active (active_in);
				strip->pack_start (*inp, false, false, 0);

				static const char* mon_lbl[3] = { "MON AUTO", "MON IN", "MON DISK" };
				const int mc = (m.monitor >= 0 && m.monitor <= 2) ? m.monitor : 0;
				mon = Gtk::manage (new Gtk::Button (mon_lbl[mc]));
				mon->set_tooltip_text ("monitoração: Auto (entrada quando armada) / In (só entrada) / Disk (só playback)");
				strip->pack_start (*mon, false, false, 0);
			}

			/* pan: knob bipolar (arrastar na vertical; duplo clique volta ao centro) */
			Gtk::Label* pan_title = label ("PAN", "mixer-pan");
			pan_title->set_xalign (0.5f);
			strip->pack_start (*pan_title, false, false, 0);
			const double pan_center = 0.5 * (m.pan_min + m.pan_max);
			Knob* pan = Gtk::manage (new Knob (m.pan_min, m.pan_max, m.pan, pan_center, false, false, true));
			pan->set_size_request (64, 64);
			pan->set_halign (Gtk::ALIGN_CENTER);
			pan->set_tooltip_text ("pan — arrastar na vertical · Shift = ajuste fino · duplo clique = centro (C) · Ctrl+clique = digitar");
			Gtk::Label* panv = label (pan_txt (m.pan, m.pan_min, m.pan_max), "mixer-pan");
			panv->set_xalign (0.5f);
			strip->pack_start (*pan, false, false, 0);
			strip->pack_start (*panv, false, false, 0);

			/* fader + 2 medidores */
			Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 3);
			row->set_vexpand (true);
			Gtk::Scale* fader = Gtk::manage (new Gtk::Scale (
			    Gtk::Adjustment::create (m.gain_db, -60.0, 6.0, 0.5, 6.0, 0.0), Gtk::ORIENTATION_VERTICAL));
			cls (*fader, "mixer-fader");
			fader->set_draw_value (false);
			fader->set_inverted (true);   /* topo = +6 dB */
			fader->set_vexpand (true);
			fader->set_size_request (32, 130);
			row->pack_start (*fader, false, false, 0);
			VuMeter* ml = Gtk::manage (new VuMeter);
			VuMeter* mr = Gtk::manage (new VuMeter);
			row->pack_start (*ml, false, false, 0);
			row->pack_start (*mr, false, false, 0);
			strip->pack_start (*row, true, true, 0);

			char dbuf[32];
			std::snprintf (dbuf, sizeof (dbuf), "%+.1f dB", m.gain_db);
			Gtk::Label* dl = label (dbuf, "mixer-db");
			dl->set_xalign (0.5f);
			strip->pack_start (*dl, false, false, 0);

			/* M · S · ● (arm) */
			Gtk::Box* btns = box (Gtk::ORIENTATION_HORIZONTAL, 3);
			btns->set_halign (Gtk::ALIGN_CENTER);
			Gtk::ToggleButton* bm = ms ("M", "mute");
			Gtk::ToggleButton* bs = ms ("S", "solo");
			bm->set_tooltip_text ("mute");
			bs->set_tooltip_text ("solo");
			bm->set_active (m.muted);
			bs->set_active (m.soloed);
			btns->pack_start (*bm, false, false, 0);
			btns->pack_start (*bs, false, false, 0);
			Gtk::ToggleButton* ba = nullptr;
			if (!m.is_master) {
				ba = ms ("●", "arm");
				ba->set_tooltip_text ("armar gravação desta trilha");
				ba->set_active (m.armed);
				btns->pack_start (*ba, false, false, 0);
			}
			strip->pack_start (*btns, false, false, 0);

			_mixer_box->pack_start (*strip, false, false, 0);

			/* a tira entra no vetor ANTES de ligar os sinais: os lambdas
			 * consultam _strip_ui pelo índice (o reserve() evita realloc) */
			StripUI u;
			u.idx  = (int) i;
			u.name = m.name;
			u.strip = strip;
			u.fader = fader; u.pan = pan; u.db = dl; u.panv = panv; u.name_entry = nm;
			u.pan_lo = m.pan_min; u.pan_hi = m.pan_max;
			u.meter[0] = ml; u.meter[1] = mr;
			u.mute = bm; u.solo = bs; u.arm = ba;
			u.input = inp; u.mon = mon; u.sends_lbl = sndl; u.monitor = m.monitor;
			_strip_ui.push_back (u);
			const int k = (int) _strip_ui.size () - 1;

			if (!m.is_master) {
				nm->signal_activate ().connect ([this, k, nm] () {
					on_route_rename (_strip_ui[k].idx, nm);
				});
				nm->signal_focus_out_event ().connect ([this, k, nm] (GdkEventFocus*) {
					on_route_rename (_strip_ui[k].idx, nm);
					return false;
				});
			}

			if (inp) {
				inp->signal_changed ().connect ([this, k, inp] () {
					if (_mixer_updating) { return; }
					_strip_ui[k].touched = (double) g_get_monotonic_time ();
					on_track_input (_strip_ui[k].idx, inp);
				});
			}
			if (mon) {
				mon->signal_clicked ().connect ([this, k] () {
					if (_mixer_updating) { return; }
					_strip_ui[k].touched = (double) g_get_monotonic_time ();
					on_track_monitor (_strip_ui[k].idx);
				});
			}

			pan->signal_value_changed ().connect ([this, k] (double) {
				if (_mixer_updating) { return; }
				StripUI& s = _strip_ui[k];
				s.touched = (double) g_get_monotonic_time ();
				std::string err;
				if (!_daw->set_pan (s.idx, s.pan->get_value (), err)) { set_status (err, true); }
				const double p = s.pan->get_value ();
				if (s.panv) { s.panv->set_text (pan_txt (p, s.pan_lo, s.pan_hi)); }
			});

			fader->signal_value_changed ().connect ([this, k] () {
				if (_mixer_updating) { return; }
				StripUI& s = _strip_ui[k];
				s.touched = (double) g_get_monotonic_time ();
				const double db = s.fader->get_value ();
				std::string err;
				if (!_daw->set_gain (s.idx, db, err)) { set_status (err, true); }
				char b[32];
				std::snprintf (b, sizeof (b), "%+.1f dB", db);
				if (s.db) { s.db->set_text (b); }
			});

			bm->signal_toggled ().connect ([this, k] () {
				if (_mixer_updating) { return; }
				StripUI& s = _strip_ui[k];
				s.touched = (double) g_get_monotonic_time ();
				std::string err;
				if (!_daw->set_mute (s.idx, s.mute->get_active (), err)) { set_status (err, true); }
			});

			bs->signal_toggled ().connect ([this, k] () {
				if (_mixer_updating) { return; }
				StripUI& s = _strip_ui[k];
				s.touched = (double) g_get_monotonic_time ();
				std::string err;
				if (!_daw->set_solo (s.idx, s.solo->get_active (), err)) { set_status (err, true); }
			});

			if (ba) {
				ba->signal_toggled ().connect ([this, k] () {
					if (_mixer_updating) { return; }
					StripUI& s = _strip_ui[k];
					s.touched = (double) g_get_monotonic_time ();
					std::string err;
					if (!_daw->set_arm (s.idx, s.arm->get_active (), err)) { set_status (err, true); }
					if (s.strip) {
						Glib::RefPtr<Gtk::StyleContext> psc = s.strip->get_style_context ();
						psc->remove_class ("armed");
						if (s.arm->get_active ()) { psc->add_class ("armed"); }
					}
				});
			}
		}
		_mixer_box->show_all ();
		_mixer_updating = false;
	}

	if (_strip_ui.size () != ss.size ()) { return; }

	/* --- valores do modelo -> widgets (sem atropelar quem está arrastando) --- */
	const double agora = (double) g_get_monotonic_time ();
	for (size_t i = 0; i < _strip_ui.size (); ++i) {
		StripUI& s = _strip_ui[i];
		const RouteStrip& m = ss[i];

		if (s.meter[0]) { s.meter[0]->set_levels (m.peak[0], m.peak[1]); }

		if ((agora - s.touched) > 500000.0) {   /* 0,5 s de folga */
			_mixer_updating = true;
			if (s.fader && std::abs (s.fader->get_value () - m.gain_db) > 0.05) { s.fader->set_value (m.gain_db); }
			if (s.pan   && std::abs (s.pan->get_value () - m.pan) > 0.02)      { s.pan->set_value (m.pan); }
			if (s.mute  && s.mute->get_active () != m.muted)  { s.mute->set_active (m.muted); }
			if (s.solo  && s.solo->get_active () != m.soloed) { s.solo->set_active (m.soloed); }
			if (s.arm   && s.arm->get_active () != m.armed)   { s.arm->set_active (m.armed); }
			if (s.mon && s.monitor != m.monitor) {
				s.monitor = m.monitor;
				static const char* mon_lbl[3] = { "MON AUTO", "MON IN", "MON DISK" };
				const int mc = (m.monitor >= 0 && m.monitor <= 2) ? m.monitor : 0;
				s.mon->set_label (mon_lbl[mc]);
			}
			_mixer_updating = false;
		}

		char b[32];
		if (s.db) { std::snprintf (b, sizeof (b), "%+.1f dB", m.gain_db); s.db->set_text (b); }
		if (s.panv) { s.panv->set_text (pan_txt (m.pan, s.pan_lo, s.pan_hi)); }
		if (s.sends_lbl) {
			const std::string stxt = m.sends.empty () ? std::string ("sem sends")
			                                          : std::to_string (m.sends.size ()) + " send(s)";
			if (s.sends_lbl->get_text () != stxt) { s.sends_lbl->set_text (stxt); }
			std::string stip;
			for (size_t si = 0; si < m.sends.size (); ++si) {
				if (si) { stip += "\n"; }
				stip += m.sends[si];
			}
			s.sends_lbl->set_tooltip_text (stip.empty () ? "nenhum send auxiliar — configure na aba FX" : stip);
		}
		if (s.name_entry && !s.name_entry->has_focus () && s.name_entry->get_text () != m.name) {
			s.name_entry->set_text (m.name);
		}
	}

	if (_mixer_info) {
		int trk = 0, bus = 0, mast = 0;
		for (size_t i = 0; i < ss.size (); ++i) {
			if (ss[i].is_master) { ++mast; continue; }
			if (ss[i].is_track)  { ++trk; } else { ++bus; }
		}
		std::string info = std::to_string (trk) + " trilhas · " + std::to_string (bus) + " buses · "
		                 + std::to_string (mast) + " master";
		/* Latência real da sessão: Route::signal_latency() do master (reflete
		 * os processadores inseridos). Sem plugins = 0 amostras = 0 ms. */
		if (_daw->attached ()) {
			double sr = 48000.0;
			if (_engine && _engine->session_open ()) {
				sr = _engine->session_sample_rate ();
			}
			const long long lat_samples = _daw->master_latency_samples ();
			if (lat_samples > 0) {
				const long long ms = (long long) ((double) lat_samples * 1000.0 / sr);
				info += " · " + std::to_string (ms) + " ms lat.";
			}
		}
		_mixer_info->set_text (info);
	}

	/* Gain staging do Scarlett: ler níveis (Level Meter) e sugerir ganho
	 * para atingir -18 dBFS (item 18). */
	if (_mixer && _mixer->is_open ()) {
		std::vector<long> meters;
		std::string meter_err;
		if (_mixer->read_meters (meters, meter_err)) {
			double peak_db = -120.0;
			for (size_t i = 0; i < meters.size (); ++i) {
				double db = (double) meters[i] / 4095.0 * 6.0206 - 90.3;
				if (db > peak_db) { peak_db = db; }
			}
			double g = spook::suggested_gain_db (peak_db);
			if (!_scarlett_state) {
				_scarlett_state = label ("Scarlett", "spook-dim");
				_mixer_box->pack_start (*_scarlett_state, false, false, 6);
			} else {
				_scarlett_state->set_text ("Scarlett");
			}
			_scarlett_state->show ();
			/* Status adicional com pico e ganho sugerido */
			std::string gs = "Scarlett: pico " + std::to_string (peak_db) + " dBFS · ganho sugerido " + std::to_string (g) + " dB";
			if (!_scarlett_gain_state) {
				_scarlett_gain_state = label (gs.c_str (), "spook-dim");
				_mixer_box->pack_start (*_scarlett_gain_state, false, false, 6);
			} else {
				_scarlett_gain_state->set_text (gs.c_str ());
			}
			_scarlett_gain_state->show ();
		}
	}
}

/* ========================================================= VOZ · FX · MASTER */

namespace {

int
find_plugin_slot (ARDOUR::Session* s, std::string const& route, std::string const& needle)
{
	const std::vector<fx::Slot> slots = fx::list (s, route);
	for (size_t i = 0; i < slots.size (); ++i) {
		std::string l = slots[i].name;
		for (char& c : l) { if (c >= 'A' && c <= 'Z') { c = (char) (c - 'A' + 'a'); } }
		if (l.find (needle) != std::string::npos) { return (int) i; }
	}
	return -1;
}

bool
ensure_route_plugin (ARDOUR::Session* s, std::string const& route,
                     std::string const& needle, std::string const& uri,
                     int& out_slot, std::string& err)
{
	out_slot = find_plugin_slot (s, route, needle);
	if (out_slot >= 0) { return true; }
	if (!fx::add_at (s, route, uri, false, err)) { return false; }
	out_slot = (int) fx::list (s, route).size () - 1;
	return out_slot >= 0;
}

bool
ensure_aux_bus_send (Daw* daw, ARDOUR::Session* s, std::string const& src_route,
                     std::string const& bus_name, std::string const& uri,
                     double send_db, std::string& err)
{
	if (!daw || !s || src_route.empty () || src_route == bus_name) { return false; }
	bool bus_exists = false;
	for (auto const& nm : daw->route_names ()) {
		if (nm == bus_name) { bus_exists = true; break; }
	}
	if (!bus_exists) {
		const std::vector<std::string> made = daw->new_audio_bus (bus_name, 2);
		if (made.empty ()) { err = "falha ao criar bus auxiliar " + bus_name; return false; }
		const std::string actual = made[0];
		if (!fx::add_at (s, actual, uri, false, err)) { return false; }
		if (uri == "urn:ardour:a-reverb") {
			fx::set_by_label (s, actual, 0, "blend", 1.0f);
			fx::set_by_label (s, actual, 0, "room size", 0.72f);
		} else if (uri == "urn:ardour:a-delay") {
			fx::set_by_label (s, actual, 0, "dry/wet", 100.0f);
			fx::set_by_label (s, actual, 0, "time", 320.0f);
			fx::set_by_label (s, actual, 0, "feedback", 28.0f);
			fx::set_by_label (s, actual, 0, "lpf", 4500.0f);
		}
	}

	int send_idx = -1;
	const std::vector<fx::SendInfo> cur = fx::sends (s, src_route);
	for (auto const& si : cur) {
		if (si.target == bus_name) { send_idx = (int) si.index; break; }
	}
	if (send_idx < 0) {
		if (!fx::add_send (s, src_route, bus_name, false, err)) { return false; }
		const std::vector<fx::SendInfo> after = fx::sends (s, src_route);
		for (auto const& si : after) {
			if (si.target == bus_name) { send_idx = (int) si.index; break; }
		}
	}
	if (send_idx >= 0) {
		fx::set_send_enabled (s, src_route, (unsigned) send_idx, true);
		fx::set_send_gain (s, src_route, (unsigned) send_idx, send_db);
	}
	return send_idx >= 0;
}

} // namespace

Gtk::Widget*
MainWindow::build_voice_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);

	Gtk::Box* top = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	top->pack_start (*strong ("VOZ · CADEIA VOCAL"), false, false, 0);

	_voice_route = combo ();
	_voice_route->set_tooltip_text ("canal de voz selecionado para regular e processar");
	_voice_route->signal_changed ().connect ([this] () {
		if (_voice_guard) { return; }
		_voice_route_name = (std::string) _voice_route->get_active_text ();
		_voice_ab_active = false;
		if (_voice_ab) { _voice_ab->set_label ("A/B"); }
		if (_voice_rack) { fx_rack_set_route (_voice_rack, _voice_route_name); }
		refresh_voice ();
	});
	top->pack_start (*_voice_route, false, false, 0);

	_voice_preset = combo ();
	_voice_preset->append ("Vocal Limpo (EQ + Comp)");
	_voice_preset->append ("Vocal Metal / Agressivo (Gate + EQ + Comp + Reverb)");
	_voice_preset->append ("Vocal Presença / Cut-Through (Gate + EQ + Comp)");
	_voice_preset->append ("Vocal Ambiente (EQ + Comp + Reverb + Delay)");
	_voice_preset->set_active (1);
	_voice_preset->set_tooltip_text ("cadeia real de plugins ACE para o canal de voz");
	top->pack_start (*_voice_preset, false, false, 0);

	Gtk::Button* apply_btn = tool ("APLICAR CADEIA", "accent");
	apply_btn->set_tooltip_text ("insere/ajusta Gate, EQ, Compressor e Sends reais na rota escolhida");
	apply_btn->signal_clicked ().connect ([this] () {
		const int kind = _voice_preset ? _voice_preset->get_active_row_number () : 0;
		apply_voice_preset (kind < 0 ? 0 : kind);
	});
	top->pack_start (*apply_btn, false, false, 0);

	_voice_ab = tool ("A/B");
	_voice_ab->set_tooltip_text ("alterna entre a cadeia processada (A) e bypass temporário (B)");
	_voice_ab->signal_clicked ().connect ([this] () {
		if (!_daw->attached () || _voice_route_name.empty ()) { return; }
		ARDOUR::Session* s = _engine->session ();
		const std::vector<fx::Slot> slots = fx::list (s, _voice_route_name);
		if (slots.empty ()) { set_status ("canal sem efeitos para A/B.", true); return; }
		if (!_voice_ab_active || _voice_ab_route != _voice_route_name) {
			_voice_ab_route = _voice_route_name;
			_voice_ab_states.clear ();
			for (size_t i = 0; i < slots.size (); ++i) {
				_voice_ab_states.push_back (slots[i].enabled);
				fx::bypass (s, _voice_route_name, (unsigned) i, false);
			}
			_voice_ab_active = true;
			_voice_ab->set_label ("B (REF)");
			set_status ("VOZ A/B: referência sem efeitos.");
		} else {
			for (size_t i = 0; i < slots.size (); ++i) {
				const bool en = (i < _voice_ab_states.size ()) ? _voice_ab_states[i] : true;
				fx::bypass (s, _voice_route_name, (unsigned) i, en);
			}
			_voice_ab_active = false;
			_voice_ab->set_label ("A (PROC)");
			set_status ("VOZ A/B: cadeia processada restaurada.");
		}
		if (_voice_rack) { fx_rack_refresh (_voice_rack); }
		refresh_voice ();
		refresh_mixer ();
	});
	top->pack_start (*_voice_ab, false, false, 0);

	_voice_bypass = tool_toggle ("LIGADO");
	_voice_bypass->set_active (true);
	_voice_bypass->set_tooltip_text ("liga/desliga todos os inserts do canal de voz (texto além da cor)");
	_voice_bypass->signal_toggled ().connect ([this] () {
		if (_voice_guard || !_daw->attached () || _voice_route_name.empty ()) { return; }
		const bool active = _voice_bypass->get_active ();
		ARDOUR::Session* s = _engine->session ();
		const std::vector<fx::Slot> slots = fx::list (s, _voice_route_name);
		for (size_t i = 0; i < slots.size (); ++i) {
			fx::bypass (s, _voice_route_name, (unsigned) i, active);
		}
		_voice_bypass->set_label (active ? "LIGADO" : "BYPASS");
		_voice_ab_active = false;
		if (_voice_ab) { _voice_ab->set_label ("A/B"); }
		if (_voice_rack) { fx_rack_refresh (_voice_rack); }
		refresh_voice ();
		refresh_mixer ();
	});
	top->pack_start (*_voice_bypass, false, false, 0);

	Gtk::Button* to_fx = tool ("ABRIR EM FX →");
	to_fx->set_tooltip_text ("abre este mesmo canal na aba FX para edição completa");
	to_fx->signal_clicked ().connect ([this] () {
		open_fx_panel (_voice_route_name, _voice_rack ? fx_rack_selected_plugin (_voice_rack) : -1, false);
	});
	top->pack_start (*to_fx, false, false, 0);
	b->pack_start (*top, false, false, 0);

	/* Macros vocais ligadas a parâmetros reais dos plugins ACE */
	Gtk::Box* macros = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	macros->pack_start (*label ("MACROS REAIS", "spook-ruler"), false, false, 0);
	struct MacroDef { const char* lbl; const char* tip; int kind; };
	static const MacroDef kMacros[] = {
		{ "+ BRILHO (3k)", "aumenta +1.5 dB em 3.2 kHz no EQ", 0 },
		{ "- LAMA (300Hz)", "corta -1.5 dB em 280-300 Hz no EQ", 1 },
		{ "+ CORPO (160Hz)", "aumenta +1.5 dB nos graves médios do EQ", 2 },
		{ "+ PUNCH (COMP)", "reduz threshold (-2 dB) e ajusta makeup (+1 dB) no compressor", 3 },
		{ "+ GATE", "sobe threshold (+3 dB) no expander/gate", 4 },
		{ "+ ESPAÇO", "aumenta send para FX Reverb (+2 dB)", 5 },
	};
	for (const MacroDef& md : kMacros) {
		Gtk::Button* mb = tool (md.lbl);
		mb->set_tooltip_text (md.tip);
		const int k = md.kind;
		mb->signal_clicked ().connect ([this, k] () { apply_voice_macro (k); });
		macros->pack_start (*mb, false, false, 0);
	}
	b->pack_start (*macros, false, false, 0);

	_voice_chain = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	b->pack_start (*_voice_chain, false, false, 0);

	_voice_state = dim ("abra uma sessão (aba PROJETO) e selecione um canal de voz.");
	b->pack_start (*_voice_state, false, false, 0);

	_voice_rack = make_fx_rack (_engine->session (), "");
	Gtk::Widget* rw = fx_rack_widget (_voice_rack);
	rw->set_vexpand (true);
	rw->set_hexpand (true);
	b->pack_start (*rw, true, true, 0);

	return b;
}

void
MainWindow::refresh_voice ()
{
	if (!_voice_route || !_voice_chain || !_voice_state) { return; }

	ARDOUR::Session* sess = _daw->attached () ? _engine->session () : nullptr;
	if (_voice_rack && _voice_last_sess != sess) {
		_voice_last_sess = sess;
		fx_rack_set_session (_voice_rack, sess);
	}

	if (!_daw->attached () || !sess) {
		_voice_guard = true;
		_voice_route->remove_all ();
		_voice_route_name.clear ();
		_voice_guard = false;
		clear (*_voice_chain);
		_voice_chain->pack_start (*dim ("(sem sessão aberta)"), false, false, 0);
		_voice_chain->show_all ();
		_voice_state->set_text ("abra uma sessão (aba PROJETO) para configurar a cadeia vocal.");
		return;
	}

	const std::vector<RouteStrip> ss = _daw->strips ();
	std::vector<std::string> candidates;
	std::string preferred;
	for (auto const& st : ss) {
		if (st.is_master) { continue; }
		candidates.push_back (st.name);
		const std::string low = minusculas (st.name);
		if (preferred.empty () && (low.find ("voz") != std::string::npos || low.find ("vocal") != std::string::npos)) {
			preferred = st.name;
		}
	}
	if (preferred.empty () && !candidates.empty ()) { preferred = candidates[0]; }

	bool found_cur = false;
	for (auto const& c : candidates) {
		if (c == _voice_route_name) { found_cur = true; break; }
	}
	if (!found_cur) { _voice_route_name = preferred; }

	_voice_guard = true;
	_voice_route->remove_all ();
	int active_idx = -1;
	for (size_t i = 0; i < candidates.size (); ++i) {
		_voice_route->append (candidates[i]);
		if (candidates[i] == _voice_route_name) { active_idx = (int) i; }
	}
	if (active_idx >= 0) { _voice_route->set_active (active_idx); }
	_voice_guard = false;

	if (_voice_rack) {
		if (fx_rack_route (_voice_rack) != _voice_route_name) {
			fx_rack_set_route (_voice_rack, _voice_route_name);
		}
	}

	clear (*_voice_chain);
	const std::vector<fx::Slot> slots = _voice_route_name.empty ()
	                                  ? std::vector<fx::Slot> ()
	                                  : fx::list (sess, _voice_route_name);
	bool any_on = false;
	if (slots.empty ()) {
		_voice_chain->pack_start (*dim ("Cadeia vazia — use APLICAR CADEIA ou adicione um plugin no painel abaixo."), false, false, 0);
	} else {
		_voice_chain->pack_start (*label ("CADEIA", "spook-ruler"), false, false, 0);
		for (size_t i = 0; i < slots.size (); ++i) {
			if (slots[i].enabled) { any_on = true; }
			Gtk::Button* sb = tool (slots[i].name + (slots[i].enabled ? "" : " (bypass)"));
			sb->set_tooltip_text ("selecionar este plugin no painel de regulagem abaixo");
			const int pi = (int) i;
			sb->signal_clicked ().connect ([this, pi] () {
				if (_voice_rack) { fx_rack_select_plugin (_voice_rack, pi); }
			});
			_voice_chain->pack_start (*sb, false, false, 0);
		}
	}
	_voice_chain->show_all ();

	_voice_guard = true;
	if (_voice_bypass) {
		const bool all_on = !slots.empty () && any_on;
		_voice_bypass->set_active (all_on);
		_voice_bypass->set_label (all_on ? "LIGADO" : "BYPASS");
	}
	_voice_guard = false;

	const std::vector<fx::SendInfo> snds = _voice_route_name.empty ()
	                                     ? std::vector<fx::SendInfo> ()
	                                     : fx::sends (sess, _voice_route_name);
	_voice_state->set_text ("Canal: " + (_voice_route_name.empty () ? std::string ("—") : _voice_route_name)
	                        + " · " + std::to_string (slots.size ()) + " insert(s) · "
	                        + std::to_string (snds.size ()) + " send(s)");
}

void
MainWindow::apply_voice_preset (int kind)
{
	if (!_daw->attached () || !_engine->session ()) {
		set_status ("abra uma sessão primeiro (aba PROJETO).", true);
		return;
	}
	if (_voice_route_name.empty ()) {
		set_status ("crie ou selecione uma trilha para aplicar a cadeia vocal.", true);
		return;
	}

	ARDOUR::Session* s = _engine->session ();
	const std::string r = _voice_route_name;
	std::string err;
	int exp_slot = -1, eq_slot = -1, comp_slot = -1;

	if (kind == 1 || kind == 2) {
		if (!ensure_route_plugin (s, r, "exp", "urn:ardour:a-exp", exp_slot, err)) {
			set_status ("Gate/Exp: " + err, true);
			return;
		}
		fx::bypass (s, r, (unsigned) exp_slot, true);
	}
	if (!ensure_route_plugin (s, r, "eq", "urn:ardour:a-eq", eq_slot, err)) {
		set_status ("EQ: " + err, true);
		return;
	}
	fx::bypass (s, r, (unsigned) eq_slot, true);

	if (!ensure_route_plugin (s, r, "comp", "urn:ardour:a-comp", comp_slot, err)) {
		set_status ("Comp: " + err, true);
		return;
	}
	fx::bypass (s, r, (unsigned) comp_slot, true);

	if (kind == 0) {
		/* Vocal Limpo */
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency l", 95.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain l", -9.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 1", 280.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 1", -2.5f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "bandwidth 1", 1.2f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 3", 3200.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 3", 2.5f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "bandwidth 3", 1.2f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency h", 10000.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain h", 1.5f);

		fx::set_by_label (s, r, (unsigned) comp_slot, "threshold", -18.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "ratio", 3.5f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "attack", 12.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "release", 90.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "knee", 3.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "makeup", 2.0f);
	} else if (kind == 1) {
		/* Vocal Metal / Agressivo */
		fx::set_by_label (s, r, (unsigned) exp_slot, "threshold", -42.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "ratio", 4.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "attack", 1.5f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "release", 120.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "knee", 2.0f);

		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency l", 110.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain l", -12.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 1", 260.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 1", -3.5f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "bandwidth 1", 1.3f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 2", 1400.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 2", 2.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "bandwidth 2", 1.1f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 3", 3500.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 3", 4.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "bandwidth 3", 1.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency h", 9500.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain h", 2.0f);

		fx::set_by_label (s, r, (unsigned) comp_slot, "threshold", -22.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "ratio", 6.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "attack", 4.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "release", 65.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "knee", 2.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "makeup", 4.5f);

		ensure_aux_bus_send (_daw.get (), s, r, "FX Reverb", "urn:ardour:a-reverb", -16.0, err);
	} else if (kind == 2) {
		/* Vocal Presença / Cut-Through */
		fx::set_by_label (s, r, (unsigned) exp_slot, "threshold", -46.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "ratio", 3.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "attack", 2.0f);
		fx::set_by_label (s, r, (unsigned) exp_slot, "release", 150.0f);

		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency l", 100.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain l", -10.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 1", 320.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 1", -3.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 3", 2800.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 3", 3.5f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 4", 5500.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 4", 2.5f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency h", 11000.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain h", 2.0f);

		fx::set_by_label (s, r, (unsigned) comp_slot, "threshold", -20.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "ratio", 4.5f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "attack", 6.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "release", 80.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "knee", 2.5f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "makeup", 3.0f);
	} else {
		/* Vocal Ambiente */
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency l", 95.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain l", -8.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 1", 250.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 1", -2.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency 3", 3000.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain 3", 2.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "frequency h", 10000.0f);
		fx::set_by_label (s, r, (unsigned) eq_slot, "gain h", 2.5f);

		fx::set_by_label (s, r, (unsigned) comp_slot, "threshold", -18.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "ratio", 3.5f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "attack", 10.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "release", 110.0f);
		fx::set_by_label (s, r, (unsigned) comp_slot, "makeup", 2.0f);

		ensure_aux_bus_send (_daw.get (), s, r, "FX Reverb", "urn:ardour:a-reverb", -11.0, err);
		ensure_aux_bus_send (_daw.get (), s, r, "FX Delay", "urn:ardour:a-delay", -15.0, err);
	}

	_voice_ab_active = false;
	if (_voice_ab) { _voice_ab->set_label ("A/B"); }
	if (_voice_rack) {
		fx_rack_refresh (_voice_rack);
		if (eq_slot >= 0) { fx_rack_select_plugin (_voice_rack, eq_slot); }
	}
	refresh_voice ();
	refresh_fx ();
	refresh_mixer ();
	refresh_routes ();
	set_status ("cadeia vocal aplicada em \"" + r + "\".");
}

void
MainWindow::apply_voice_macro (int kind)
{
	if (!_daw->attached () || !_engine->session () || _voice_route_name.empty ()) {
		set_status ("abra uma sessão e selecione um canal de voz primeiro.", true);
		return;
	}
	ARDOUR::Session* s = _engine->session ();
	const std::string r = _voice_route_name;
	std::string err;
	int slot = -1;
	bool ok = false;

	if (kind == 0) {
		if (ensure_route_plugin (s, r, "eq", "urn:ardour:a-eq", slot, err)) {
			ok = fx::adjust_by_label (s, r, (unsigned) slot, "gain 3", 1.5f);
		}
	} else if (kind == 1) {
		if (ensure_route_plugin (s, r, "eq", "urn:ardour:a-eq", slot, err)) {
			ok = fx::adjust_by_label (s, r, (unsigned) slot, "gain 1", -1.5f);
		}
	} else if (kind == 2) {
		if (ensure_route_plugin (s, r, "eq", "urn:ardour:a-eq", slot, err)) {
			ok = fx::adjust_by_label (s, r, (unsigned) slot, "gain l", 1.5f);
		}
	} else if (kind == 3) {
		if (ensure_route_plugin (s, r, "comp", "urn:ardour:a-comp", slot, err)) {
			ok = fx::adjust_by_label (s, r, (unsigned) slot, "threshold", -2.0f);
			fx::adjust_by_label (s, r, (unsigned) slot, "makeup", 1.0f);
		}
	} else if (kind == 4) {
		if (ensure_route_plugin (s, r, "exp", "urn:ardour:a-exp", slot, err)) {
			ok = fx::adjust_by_label (s, r, (unsigned) slot, "threshold", 3.0f);
		}
	} else if (kind == 5) {
		const std::vector<fx::SendInfo> snds = fx::sends (s, r);
		int rev_idx = -1;
		double cur_db = -18.0;
		for (auto const& si : snds) {
			if (minusculas (si.target).find ("reverb") != std::string::npos) {
				rev_idx = (int) si.index;
				cur_db = si.gain_db;
				break;
			}
		}
		if (rev_idx < 0) {
			ok = ensure_aux_bus_send (_daw.get (), s, r, "FX Reverb", "urn:ardour:a-reverb", -14.0, err);
		} else {
			fx::set_send_enabled (s, r, (unsigned) rev_idx, true);
			ok = fx::set_send_gain (s, r, (unsigned) rev_idx, std::min (6.0, cur_db + 2.0));
		}
	}

	if (!ok && !err.empty ()) { set_status (err, true); return; }
	if (_voice_rack) {
		fx_rack_refresh (_voice_rack);
		if (slot >= 0) { fx_rack_select_plugin (_voice_rack, slot); }
	}
	refresh_voice ();
	refresh_mixer ();
	refresh_routes ();
	set_status ("macro vocal aplicada em \"" + r + "\".");
}

Gtk::Widget*
MainWindow::build_fx_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);

	Gtk::Box* top = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	top->pack_start (*strong ("FX · INSERTS & SENDS"), false, false, 0);

	_fx_route = combo ();
	_fx_route->set_tooltip_text ("selecione o canal, bus ou master para editar inserts e sends");
	_fx_route->signal_changed ().connect ([this] () {
		if (_fx_guard) { return; }
		_fx_route_name = (std::string) _fx_route->get_active_text ();
		if (_fx_rack) { fx_rack_set_route (_fx_rack, _fx_route_name); }
		refresh_fx ();
	});
	top->pack_start (*_fx_route, false, false, 0);

	Gtk::Button* bus_rev = tool ("+ BUS REVERB");
	bus_rev->set_tooltip_text ("cria um bus estéreo com ACE Reverb (100% wet) para receber sends");
	bus_rev->signal_clicked ().connect ([this] () {
		if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
		const std::vector<std::string> made = _daw->new_audio_bus ("FX Reverb", 2);
		if (made.empty ()) { set_status ("não foi possível criar o bus de reverb.", true); return; }
		std::string err;
		if (fx::add_at (_engine->session (), made[0], "urn:ardour:a-reverb", false, err)) {
			fx::set_by_label (_engine->session (), made[0], 0, "blend", 1.0f);
			fx::set_by_label (_engine->session (), made[0], 0, "room size", 0.72f);
		}
		_fx_route_name = made[0];
		refresh_routes ();
		refresh_mixer ();
		refresh_fx ();
		set_status ("bus auxiliar criado: " + made[0]);
	});
	top->pack_start (*bus_rev, false, false, 0);

	Gtk::Button* bus_del = tool ("+ BUS DELAY");
	bus_del->set_tooltip_text ("cria um bus estéreo com ACE Delay (100% wet) para receber sends");
	bus_del->signal_clicked ().connect ([this] () {
		if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
		const std::vector<std::string> made = _daw->new_audio_bus ("FX Delay", 2);
		if (made.empty ()) { set_status ("não foi possível criar o bus de delay.", true); return; }
		std::string err;
		if (fx::add_at (_engine->session (), made[0], "urn:ardour:a-delay", false, err)) {
			fx::set_by_label (_engine->session (), made[0], 0, "dry/wet", 100.0f);
			fx::set_by_label (_engine->session (), made[0], 0, "time", 320.0f);
			fx::set_by_label (_engine->session (), made[0], 0, "feedback", 28.0f);
			fx::set_by_label (_engine->session (), made[0], 0, "lpf", 4500.0f);
		}
		_fx_route_name = made[0];
		refresh_routes ();
		refresh_mixer ();
		refresh_fx ();
		set_status ("bus auxiliar criado: " + made[0]);
	});
	top->pack_start (*bus_del, false, false, 0);

	Gtk::Button* to_mix = tool ("VOLTAR AO MIXER");
	to_mix->signal_clicked ().connect ([this] () {
		if (_nb) { _nb->set_current_page (kTabMixer); }
	});
	top->pack_start (*to_mix, false, false, 0);
	b->pack_start (*top, false, false, 0);

	_fx_state = dim ("abra uma sessão (aba PROJETO) e clique em + FX num canal ou escolha acima.");
	b->pack_start (*_fx_state, false, false, 0);

	_fx_rack = make_fx_rack (_engine->session (), "");
	Gtk::Widget* rw = fx_rack_widget (_fx_rack);
	rw->set_vexpand (true);
	rw->set_hexpand (true);
	b->pack_start (*rw, true, true, 0);

	return b;
}

void
MainWindow::refresh_fx ()
{
	if (!_fx_route || !_fx_state) { return; }

	ARDOUR::Session* sess = _daw->attached () ? _engine->session () : nullptr;
	if (_fx_rack && _fx_last_sess != sess) {
		_fx_last_sess = sess;
		fx_rack_set_session (_fx_rack, sess);
	}

	if (!_daw->attached () || !sess) {
		_fx_guard = true;
		_fx_route->remove_all ();
		_fx_route_name.clear ();
		_fx_guard = false;
		_fx_state->set_text ("abra uma sessão (aba PROJETO) para editar inserts e sends.");
		return;
	}

	const std::vector<std::string> names = _daw->route_names ();
	bool found = false;
	for (auto const& n : names) {
		if (n == _fx_route_name) { found = true; break; }
	}
	if (!found) {
		_fx_route_name = names.empty () ? std::string () : names[0];
	}

	_fx_guard = true;
	_fx_route->remove_all ();
	int active_idx = -1;
	for (size_t i = 0; i < names.size (); ++i) {
		_fx_route->append (names[i]);
		if (names[i] == _fx_route_name) { active_idx = (int) i; }
	}
	if (active_idx >= 0) { _fx_route->set_active (active_idx); }
	_fx_guard = false;

	if (_fx_rack && fx_rack_route (_fx_rack) != _fx_route_name) {
		fx_rack_set_route (_fx_rack, _fx_route_name);
	}

	const size_t nplug = _fx_route_name.empty () ? 0 : fx::list (sess, _fx_route_name).size ();
	const size_t nsnd  = _fx_route_name.empty () ? 0 : fx::sends (sess, _fx_route_name).size ();
	_fx_state->set_text ("Rota: " + (_fx_route_name.empty () ? std::string ("—") : _fx_route_name)
	                     + " · " + std::to_string (nplug) + " insert(s) · "
	                     + std::to_string (nsnd) + " send(s) · painel não-modal sincronizado com o mixer");
}

void
MainWindow::open_fx_panel (std::string const& route, int plugin, bool voice)
{
	if (voice) {
		_voice_route_name = route;
		if (_nb) { _nb->set_current_page (kTabVoice); }
		refresh_voice ();
		if (_voice_rack) {
			fx_rack_set_route (_voice_rack, _voice_route_name);
			if (plugin >= 0) { fx_rack_select_plugin (_voice_rack, plugin); }
		}
	} else {
		_fx_route_name = route;
		if (_nb) { _nb->set_current_page (kTabFx); }
		refresh_fx ();
		if (_fx_rack) {
			fx_rack_set_route (_fx_rack, _fx_route_name);
			if (plugin >= 0) { fx_rack_select_plugin (_fx_rack, plugin); }
		}
	}
}

Gtk::Widget*
MainWindow::build_master_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 10, 12);

	Gtk::Box* c1 = card ("MONITORAÇÃO DO MASTER");
	Gtk::Box* meters = box (Gtk::ORIENTATION_HORIZONTAL, 16);
	Gtk::Box* vu_box = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	vu_box->set_size_request (44, 170);
	_master_meter[0] = Gtk::manage (new VuMeter);
	_master_meter[1] = Gtk::manage (new VuMeter);
	vu_box->pack_start (*_master_meter[0], false, false, 0);
	vu_box->pack_start (*_master_meter[1], false, false, 0);
	meters->pack_start (*vu_box, false, false, 0);

	Gtk::Box* info = box (Gtk::ORIENTATION_VERTICAL, 6);
	_master_peak = label ("Pico: — dBFS", "spook-strong");
	_master_latency = label ("Latência total da cadeia: —", "spook-cyan");
	_master_state = dim ("abra uma sessão para medir o bus master.");
	info->pack_start (*_master_peak, false, false, 0);
	info->pack_start (*_master_latency, false, false, 0);
	info->pack_start (*_master_state, false, false, 0);

	Gtk::Button* mfx = push ("ABRIR FX DO MASTER →", "cyan");
	mfx->set_halign (Gtk::ALIGN_START);
	mfx->set_tooltip_text ("inserir ou regular EQ/Limiter no bus master na aba FX");
	mfx->signal_clicked ().connect ([this] () {
		if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
		const std::string mn = _daw->master_name ();
		if (!mn.empty ()) { open_fx_panel (mn, -1, false); }
	});
	info->pack_start (*mfx, false, false, 0);
	meters->pack_start (*info, true, true, 0);
	c1->pack_start (*meters, false, false, 0);
	b->pack_start (*c1, false, false, 0);

	Gtk::Box* c2 = card ("EXPORTAÇÃO FINAL (RENDER DO MASTER)");
	Gtk::Box* ex_row = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	ex_row->pack_start (*strong ("Formato"), false, false, 0);
	_export_fmt = combo ();
	_export_fmt->set_tooltip_text ("formato do arquivo exportado do master");
	_export_fmt->append ("WAV @ session-rate");
	_export_fmt->append ("FLAC");
	_export_fmt->append ("MP3");
	_export_fmt->append ("Ogg/Vorbis");
	_export_fmt->set_active (0);
	ex_row->pack_start (*_export_fmt, false, false, 0);

	Gtk::Button* bex = push ("EXPORTAR MASTER", "accent");
	bex->set_tooltip_text ("exportar o mix do master no formato escolhido (faixa inteira da sessão)");
	bex->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_export_master));
	ex_row->pack_start (*bex, false, false, 0);
	c2->pack_start (*ex_row, false, false, 0);
	c2->pack_start (*dim ("O arquivo é gravado na pasta export/ da sessão atual usando SimpleExport do libardour."), false, false, 0);
	b->pack_start (*c2, false, false, 0);

	b->pack_start (*Gtk::manage (new Gtk::Label ("")), true, true, 0);
	return b;
}

void
MainWindow::refresh_master ()
{
	if (!_master_peak || !_master_latency || !_master_state) { return; }
	if (!_daw->attached ()) {
		if (_master_meter[0]) { _master_meter[0]->set_levels (-120.0f, -120.0f); }
		if (_master_meter[1]) { _master_meter[1]->set_levels (-120.0f, -120.0f); }
		_master_peak->set_text ("Pico: — dBFS");
		_master_latency->set_text ("Latência total da cadeia: —");
		_master_state->set_text ("abra uma sessão (aba PROJETO) para monitorar e exportar o master.");
		return;
	}

	const std::vector<RouteStrip> ss = _daw->strips ();
	RouteStrip master;
	bool has_master = false;
	for (auto const& st : ss) {
		if (st.is_master) { master = st; has_master = true; break; }
	}
	if (has_master) {
		if (_master_meter[0]) { _master_meter[0]->set_levels (master.peak[0], master.peak[0]); }
		if (_master_meter[1]) { _master_meter[1]->set_levels (master.peak[1], master.peak[1]); }
		char buf[96];
		if (master.peak[0] <= -120.0f && master.peak[1] <= -120.0f) {
			std::snprintf (buf, sizeof (buf), "Pico L/R: silêncio · Fader %+.1f dB", master.gain_db);
		} else {
			std::snprintf (buf, sizeof (buf), "Pico L/R: %.1f / %.1f dBFS · Fader %+.1f dB",
			               master.peak[0], master.peak[1], master.gain_db);
		}
		_master_peak->set_text (buf);

		const long long lat = _daw->master_latency_samples ();
		double sr = _engine && _engine->session_open () ? _engine->session_sample_rate () : 48000.0;
		if (sr < 1.0) { sr = 48000.0; }
		const double ms = (double) lat * 1000.0 / sr;
		std::snprintf (buf, sizeof (buf), "Latência total da cadeia: %lld amostras (%.1f ms)", lat, ms);
		_master_latency->set_text (buf);
		_master_state->set_text ("Master ativo: " + master.name + " · "
		                          + std::to_string (master.plugins.size ()) + " plugin(s) inserido(s)");
	} else {
		_master_state->set_text ("bus master indisponível.");
	}
}

/* ================================================================ ARRANJO
 *
 * Inspirado na Arrange View do Studio One e na Tracks Area do Logic: a régua
 * temporal fica acima, as faixas ficam em lanes e as seções globais são
 * blocos coloridos. Nesta etapa o modelo real são Location::IsRangeMarker do
 * SPECTER — portanto as seções sobrevivem save/reopen e servem inclusive para
 * loop, markers e export. Não fingimos que os blocos sejam áudio gravado. */

Gtk::Widget*
MainWindow::build_arrange_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);
	Gtk::Box* tools = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	tools->pack_start (*strong ("ARRANGER"), false, false, 0);
	_arrange_name = entry ("Intro, Verso, Refrão…");
	_arrange_name->set_text ("Intro");
	_arrange_name->set_hexpand (true);
	tools->pack_start (*_arrange_name, true, true, 0);
	tools->pack_start (*label ("COMPASSOS", "spook-ruler"), false, false, 0);
	_arrange_bars = Gtk::manage (new Gtk::SpinButton (Gtk::Adjustment::create (8.0, 1.0, 256.0, 1.0, 4.0, 0.0), 1.0, 0));
	_arrange_bars->set_numeric (true);
	_arrange_bars->set_tooltip_text ("duração da nova seção no cursor");
	tools->pack_start (*_arrange_bars, false, false, 0);
	tools->pack_start (*label ("ZOOM", "spook-ruler"), false, false, 0);
	_arrange_zoom = Gtk::manage (new Gtk::Scale (Gtk::Adjustment::create (32.0, 8.0, 128.0, 1.0, 8.0, 0.0), Gtk::ORIENTATION_HORIZONTAL));
	_arrange_zoom->set_draw_value (false);
	_arrange_zoom->set_size_request (90, -1);
	_arrange_zoom->set_tooltip_text ("quantos compassos aparecem na tela");
	_arrange_zoom->signal_value_changed ().connect ([this] () { refresh_arrange (); });
	tools->pack_start (*_arrange_zoom, false, false, 0);
	Gtk::Button* add = push ("+ SEÇÃO", "accent");
	add->set_tooltip_text ("cria seção global no cursor (Arranger Track do Studio One)");
	add->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_add));
	tools->pack_start (*add, false, false, 0);
	_arrange_midi_track = combo ();
	_arrange_midi_track->set_size_request (135, -1);
	_arrange_midi_track->set_tooltip_text ("trilha MIDI que receberá o clip vazio");
	tools->pack_start (*_arrange_midi_track, false, false, 0);
	Gtk::Button* clip = push ("+ CLIP MIDI", "cyan");
	clip->set_tooltip_text ("cria um clip MIDI real, vazio e editável, no cursor");
	clip->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_midi_clip));
	tools->pack_start (*clip, false, false, 0);
	Gtk::Button* dup_clip = push ("DUP CLIP", nullptr);
	dup_clip->set_tooltip_text ("duplica o clip selecionado à direita");
	dup_clip->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_clip_duplicate));
	tools->pack_start (*dup_clip, false, false, 0);
	Gtk::Button* del_clip = push ("APAGAR CLIP", "danger");
	del_clip->set_tooltip_text ("apaga o clip selecionado");
	del_clip->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_clip_delete));
	tools->pack_start (*del_clip, false, false, 0);
	Gtk::Button* fade_clip = push ("TOGGLE FADE", nullptr);
	fade_clip->set_tooltip_text ("ativa/desativa fade in no clip selecionado");
	fade_clip->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_clip_fade_toggle));
	tools->pack_start (*fade_clip, false, false, 0);
	Gtk::Button* piano = push ("PIANO ROLL", "accent");
	piano->set_tooltip_text ("abre o editor de notas do clip MIDI selecionado");
	piano->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_piano_roll_open));
	tools->pack_start (*piano, false, false, 0);
	b->pack_start (*tools, false, false, 0);
	Gtk::Box* audio_tools = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	audio_tools->pack_start (*dim ("AUDIO CLIP"), false, false, 0);
	_arrange_audio_track = combo ();
	_arrange_audio_track->set_size_request (170, -1);
	_arrange_audio_track->set_tooltip_text ("trilha de áudio que receberá o arquivo importado");
	audio_tools->pack_start (*_arrange_audio_track, false, false, 0);
	Gtk::Button* import = push ("IMPORTAR ÁUDIO", nullptr);
	import->set_tooltip_text ("adiciona um arquivo de áudio como Region real; não toca nem arma entrada");
	import->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_arranger_import_audio));
	audio_tools->pack_start (*import, false, false, 0);
	audio_tools->pack_start (*dim ("WAV · FLAC · AIFF · MP3 · OGG — fonte externa, sem playback automático"), false, false, 0);
	b->pack_start (*audio_tools, false, false, 0);

	_arrange_state = dim ("abra uma sessão para criar seções.");
	b->pack_start (*_arrange_state, false, false, 0);
	b->pack_start (*dim ("Clique na régua ou numa lane para mover o cursor. As seções são regiões globais: Intro, Verso, Refrão, Ponte…"), false, false, 0);

	_arrange_canvas = Gtk::manage (new Gtk::DrawingArea);
	cls (*_arrange_canvas, "arrange-canvas");
	/* O canvas recebe o foco ao abrir o Arranjo (ver on_switch_page):
	 * sem isso o GTK foca o campo de nome da seção e Espaço/R/L/M viram texto. */
	_arrange_canvas->set_can_focus (true);
	_arrange_canvas->add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK);

	/* Geometria ÚNICA do Arranjo (desenho, clique e arraste): px_bar deriva
	 * da largura REAL do canvas dividida por total_bars. Antes o desenho
	 * usava total_bars e o clique/arraste usavam visible_bars — com a
	 * sessão maior que a tela, o clique caía no compasso errado. */
	struct ArrangeGeom { double samples_bar = 0; double px_bar = 0; int total_bars = 0; int visible_bars = 0; };
	auto arrange_geom = [this] (double width) -> ArrangeGeom {
		ArrangeGeom g;
		const double sr = (_engine->session_open () && _engine->session_sample_rate () > 0) ? _engine->session_sample_rate () : 48000.0;
		const double bpm = (_daw->attached () && _daw->bpm () > 1.0) ? _daw->bpm () : 120.0;
		const int beats = _daw->attached () ? _daw->meter_beats () : 4;
		g.samples_bar = sr * (60.0 / bpm) * beats;
		g.visible_bars = _arrange_zoom ? (int) std::lround (_arrange_zoom->get_value ()) : 32;
		long long session_end_samples = 0;
		if (_daw->attached ()) {
			for (auto const& m : _daw->markers ()) {
				if (m.kind == "REGIÃO" && m.end > session_end_samples) { session_end_samples = m.end; }
			}
			for (auto const& c : _daw->clips ()) {
				if (c.end > session_end_samples) { session_end_samples = c.end; }
			}
		}
		if (session_end_samples == 0) { session_end_samples = (long long) (sr * 60.0 * 4.0); }
		g.total_bars = std::max (g.visible_bars, (int) std::ceil ((double) session_end_samples / g.samples_bar));
		g.px_bar = std::max (10.0, (width - 150.0) / g.total_bars);
		return g;
	};

	_arrange_canvas->signal_draw ().connect ([this, arrange_geom] (Cairo::RefPtr<Cairo::Context> const& cr) -> bool {
		const Gtk::Allocation a = _arrange_canvas->get_allocation ();
		const double w = a.get_width (), h = a.get_height ();
		cr->set_source_rgb (0.027, 0.035, 0.050); cr->paint ();
		const double left = 150.0, ruler = 30.0;
		const ArrangeGeom geom = arrange_geom (w);
		const double samples_bar = geom.samples_bar;
		const int visible_bars = geom.visible_bars;
		const int total_bars = geom.total_bars;
		const double px_bar = geom.px_bar;
		const std::vector<RouteStrip> ss = _daw->attached () ? _daw->strips () : std::vector<RouteStrip> ();
		const std::vector<MarkerInfo> ms = _daw->attached () ? _daw->markers () : std::vector<MarkerInfo> ();
		const double lane_h = std::max (52.0, (h - ruler) / std::max (1, (int) ss.size ()));

		/* régua e grid de compassos - desenha TODOS os compassos */
		cr->set_source_rgb (0.055, 0.071, 0.10); cr->rectangle (0, 0, w, ruler); cr->fill ();
		for (int bar = 0; bar <= total_bars; ++bar) {
			const double x = left + bar * px_bar;
			cr->set_source_rgba (0.20, 0.26, 0.35, bar % 4 == 0 ? 0.75 : 0.36);
			cr->rectangle (x, 0, 1, h); cr->fill ();
			if (bar < visible_bars) {
				cr->set_source_rgb (0.48, 0.56, 0.68);
				cr->select_font_face ("Sans", Cairo::FONT_SLANT_NORMAL, Cairo::FONT_WEIGHT_BOLD);
				cr->set_font_size (10); cr->move_to (x + 4, 19);
				cr->show_text (std::to_string (bar + 1));
			}
		}
		cr->set_source_rgb (0.055, 0.071, 0.10); cr->rectangle (0, ruler, left, h - ruler); cr->fill ();

		/* lanes: Track List integrada à esquerda */
		for (size_t i = 0; i < ss.size (); ++i) {
			const double y = ruler + i * lane_h;
			cr->set_source_rgba (i % 2 ? 0.045 : 0.055, i % 2 ? 0.060 : 0.070, i % 2 ? 0.085 : 0.10, 1.0);
			cr->rectangle (left, y, w - left, lane_h - 1); cr->fill ();
			cr->set_source_rgb (0.12, 0.16, 0.22); cr->rectangle (0, y + lane_h - 1, w, 1); cr->fill ();
			const unsigned int c = ss[i].color ? ss[i].color : (ss[i].is_midi ? 0xb98bffffu : 0x34e1e1ffu);
			cr->set_source_rgba (((c >> 24) & 255) / 255.0, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, 0.85);
			cr->rectangle (8, y + 11, 4, lane_h - 22); cr->fill ();
			cr->set_source_rgb (0.82, 0.86, 0.92); cr->set_font_size (11); cr->move_to (20, y + 24);
			std::string nm = ss[i].name; if (nm.size () > 18) { nm = nm.substr (0, 17) + "…"; }
			cr->show_text (nm);
			cr->set_source_rgb (0.42, 0.48, 0.58); cr->set_font_size (9); cr->move_to (20, y + 41);
			cr->show_text (ss[i].is_master ? "MASTER" : (ss[i].is_midi ? "MIDI" : "AUDIO"));
		}

		/* Clips são regiões materiais de Playlists: uma instância desenhada na
		 * lane dela, não uma simulação visual. */
		const std::vector<ClipInfo> clips = _daw->attached () ? _daw->clips () : std::vector<ClipInfo> ();
		for (size_t i = 0; i < clips.size (); ++i) {
			if (clips[i].route_idx < 0 || (size_t) clips[i].route_idx >= ss.size ()) { continue; }
			const double y = ruler + clips[i].route_idx * lane_h + 7;
			const double x = left + ((double) clips[i].start / samples_bar) * px_bar;
			const double end = left + ((double) clips[i].end / samples_bar) * px_bar;
			if (end <= left || x >= w) { continue; }
			const unsigned int c = ss[(size_t) clips[i].route_idx].color ? ss[(size_t) clips[i].route_idx].color : 0x34e1e1ffu;
			const double bx = std::max (left, x), bw = std::max (4.0, std::min (w, end) - bx), bh = lane_h - 14;
			const bool selected = !_arrange_selected_id.empty () && clips[i].id == _arrange_selected_id;
			cr->set_source_rgba (((c >> 24) & 255) / 255.0, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, selected ? 0.62 : 0.38);
			cr->rectangle (bx, y, bw, bh); cr->fill ();
			cr->set_source_rgba (((c >> 24) & 255) / 255.0, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, 0.95);
			cr->rectangle (bx, y, 3, bh); cr->fill ();
			if (selected) { cr->set_source_rgb (1.0, 0.24, 0.55); cr->set_line_width (2); cr->rectangle (bx + 1, y + 1, bw - 2, bh - 2); cr->stroke (); }
			/* Região de áudio: mini-waveform baseada nos samples verdadeiros da
			 * AudioSource. É uma prévia segura no canvas; não aciona playback. */
			if (!clips[i].is_midi) {
				const int columns = std::max (1, (int) std::min (180.0, bw - 10.0));
				std::string wave_err;
				const std::vector<float> peaks = _daw->audio_waveform (clips[i].id, columns, wave_err);
				if (!peaks.empty ()) {
					cr->set_source_rgba (0.90, 0.96, 1.0, 0.48); cr->set_line_width (1);
					for (size_t col = 0; col < peaks.size (); ++col) {
						const double cx = bx + 5 + col * std::max (1.0, (bw - 10) / peaks.size ());
						const double amp = std::min ((bh - 10) / 2.0, peaks[col] * (bh - 10) / 2.0);
						cr->move_to (cx, y + bh / 2.0 - amp); cr->line_to (cx, y + bh / 2.0 + amp);
					}
					cr->stroke ();
				}
			}
			cr->set_source_rgb (0.91, 0.95, 1.0); cr->set_font_size (10); cr->move_to (std::max (left, x) + 8, y + 17);
			cr->show_text (clips[i].is_midi ? "♫ " + clips[i].name : clips[i].name);
		}

		/* Arranger Sections atravessam todas as lanes: são globais, igual Studio One. */
		const double lanes_h = std::max (0.0, h - ruler);
		for (size_t i = 0; i < ms.size (); ++i) {
			if (ms[i].kind != "REGIÃO") { continue; }
			const double x = left + ((double) ms[i].start / samples_bar) * px_bar;
			const double end = left + ((double) ms[i].end / samples_bar) * px_bar;
			if (end <= left || x >= w) { continue; }
			const unsigned int pal[] = { 0xff3d8bu, 0x34e1e1u, 0xb98bffu, 0xffb020u, 0x25e08au };
			const unsigned int p = pal[i % 5];
			const double sx = std::max (left, x);
			const double sw_width = std::min (w, end) - sx;
			/* Faixa sutil no fundo das lanes e faixa destacada no topo (seção header) */
			cr->set_source_rgba (((p >> 16) & 255) / 255.0, ((p >> 8) & 255) / 255.0, (p & 255) / 255.0, 0.05);
			cr->rectangle (sx, ruler, sw_width, lanes_h); cr->fill ();
			cr->set_source_rgba (((p >> 16) & 255) / 255.0, ((p >> 8) & 255) / 255.0, (p & 255) / 255.0, 0.30);
			cr->rectangle (sx, ruler, sw_width, 22); cr->fill ();
			cr->set_source_rgba (((p >> 16) & 255) / 255.0, ((p >> 8) & 255) / 255.0, (p & 255) / 255.0, 0.9);
			cr->rectangle (sx, ruler, 3, lanes_h); cr->fill ();
			cr->set_font_size (10); cr->move_to (sx + 7, ruler + 15); cr->show_text (ms[i].name);
		}

		/* playhead */
		const long long pos = _daw->attached () ? _daw->position () : 0;
		const double px = left + ((double) pos / samples_bar) * px_bar;
		if (px >= left && px <= w) {
			cr->set_source_rgb (1.0, 0.24, 0.55); cr->rectangle (px, 0, 2, h); cr->fill ();
			cr->move_to (px - 5, 0); cr->line_to (px + 7, 0); cr->line_to (px + 1, 8); cr->close_path (); cr->fill ();
		}
		return true;
	});
	_arrange_canvas->signal_button_press_event ().connect ([this, arrange_geom] (GdkEventButton* ev) -> bool {
		if (!_daw->attached () || ev->x < 150.0) { return false; }
		const Gtk::Allocation a = _arrange_canvas->get_allocation ();
		const ArrangeGeom geom = arrange_geom ((double) a.get_width ());
		const double samples_bar = geom.samples_bar;
		const double px_bar = geom.px_bar;
		const double ruler = 30.0, lane_h = std::max (52.0, ((double) a.get_height () - ruler) / std::max (1, (int) _daw->strips ().size ()));
		const std::vector<ClipInfo> clips = _daw->clips ();
		for (size_t i = 0; i < clips.size (); ++i) {
			const double y = ruler + clips[i].route_idx * lane_h + 7;
			const double x = 150.0 + ((double) clips[i].start / samples_bar) * px_bar;
			const double end = 150.0 + ((double) clips[i].end / samples_bar) * px_bar;
			if (ev->y >= y && ev->y <= y + lane_h - 14 && ev->x >= x && ev->x <= end) {
				_arrange_selected_id = clips[i].id;
				_arrange_drag_id = clips[i].id;
				_arrange_drag_resize = ev->x >= end - 10.0;
				/* Início do gesto: a partir daqui, mover/redimensionar só
				 * vira UM passo de undo (fechado no release). */
				{ std::string edit_err; _daw->clip_edit_begin (clips[i].id, _arrange_drag_resize ? "SPOOK: redimensionar clip" : "SPOOK: mover clip", edit_err); }
				const long long at = (long long) std::llround (((ev->x - 150.0) / px_bar) * samples_bar);
				_arrange_drag_offset = at - clips[i].start;
				refresh_arrange (); return true;
			}
		}
		_arrange_selected_id.clear ();
		_daw->locate ((long long) std::llround (((ev->x - 150.0) / px_bar) * samples_bar));
		refresh_transport (); refresh_arrange ();
		return true;
	});
	_arrange_canvas->signal_motion_notify_event ().connect ([this, arrange_geom] (GdkEventMotion* ev) -> bool {
		if (_arrange_drag_id.empty () || !_daw->attached ()) { return false; }
		const Gtk::Allocation a = _arrange_canvas->get_allocation ();
		const ArrangeGeom geom = arrange_geom ((double) a.get_width ());
		const double samples_bar = geom.samples_bar;
		const double px_bar = geom.px_bar;
		const long long at = (long long) std::llround (((ev->x - 150.0) / px_bar) * samples_bar);
		/* Snap de um compasso aplicado à POSIÇÃO DO CLIP, não à do mouse:
		 * snapar o mouse e subtrair o offset depois deixava o clip fora do
		 * compasso. No resize, o snap vai no novo fim do clip. */
		auto snap_bar = [samples_bar] (long long v) {
			return std::max (0LL, (long long) std::llround ((double) v / samples_bar) * (long long) std::llround (samples_bar));
		};
		std::string err;
		bool ok = false;
		if (_arrange_drag_resize) { ok = _daw->resize_clip (_arrange_drag_id, snap_bar (at), err); }
		else { ok = _daw->move_clip (_arrange_drag_id, snap_bar (at - _arrange_drag_offset), err); }
		if (!ok && !err.empty ()) { set_status (err, true); }
		refresh_arrange (); return true;
	});
	_arrange_canvas->signal_button_release_event ().connect ([this] (GdkEventButton*) -> bool {
		if (!_arrange_drag_id.empty ()) {
			_arrange_drag_id.clear (); _arrange_drag_resize = false;
			/* Fecha o gesto como um único passo de undo/redo. */
			std::string edit_err;
			if (!_daw->clip_edit_end (edit_err)) { set_status (edit_err, true); }
			else { set_status ("clip atualizado (snap por compasso; Ctrl+Z desfaz)."); }
		}
		return true;
	});

	/* ScrolledWindow para scroll horizontal do arranger */
	Gtk::ScrolledWindow* arrange_sc = Gtk::manage (new Gtk::ScrolledWindow);
	arrange_sc->add (*_arrange_canvas);
	arrange_sc->set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
	arrange_sc->set_hexpand (true);
	arrange_sc->set_vexpand (true);
	arrange_sc->set_min_content_width (800);
	b->pack_start (*arrange_sc, true, true, 0);
	return b;
}

void
MainWindow::on_arranger_add ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	std::string err;
	const std::string nome = _arrange_name ? std::string (_arrange_name->get_text ()) : std::string ();
	const int bars = _arrange_bars ? _arrange_bars->get_value_as_int () : 8;
	if (!_daw->add_arranger_section (nome, bars, err)) { set_status (err, true); return; }
	refresh_arrange (); refresh_markers ();
	set_status ("seção do Arranger criada no cursor: " + (nome.empty () ? std::string ("Seção") : nome));
}

void
MainWindow::on_arranger_midi_clip ()
{
	if (!_daw->attached () || !_arrange_midi_track) { set_status ("abra uma sessão primeiro.", true); return; }
	const int idx = _arrange_midi_track->get_active_row_number ();
	if (idx < 0) { set_status ("crie ou selecione uma trilha MIDI primeiro.", true); return; }
	/* O combo armazena a posição na lista de MIDI; resolver na ordem verdadeira
	 * das rotas evita que Audio/Master desloquem o índice. */
	const std::vector<RouteStrip> ss = _daw->strips ();
	int midi_n = -1, route_idx = -1;
	for (size_t i = 0; i < ss.size (); ++i) {
		if (!ss[i].is_midi || ss[i].is_master) { continue; }
		if (++midi_n == idx) { route_idx = (int) i; break; }
	}
	if (route_idx < 0) { set_status ("trilha MIDI selecionada não existe mais.", true); return; }
	std::string err;
	const std::string nome = _arrange_name ? std::string (_arrange_name->get_text ()) : std::string ();
	const int bars = _arrange_bars ? _arrange_bars->get_value_as_int () : 8;
	if (!_daw->add_midi_clip (route_idx, nome, bars, err)) { set_status (err, true); return; }
	refresh_arrange ();
	set_status ("clip MIDI real criado no cursor: " + (nome.empty () ? std::string ("MIDI clip") : nome));
}

void
MainWindow::on_arranger_clip_duplicate ()
{
	if (!_daw->attached () || _arrange_selected_id.empty ()) { set_status ("selecione um clip no Arranjo primeiro.", true); return; }
	std::string err;
	if (!_daw->duplicate_clip (_arrange_selected_id, err)) { set_status (err, true); return; }
	refresh_arrange (); set_status ("clip duplicado à direita.");
}

void
MainWindow::on_arranger_clip_delete ()
{
	if (!_daw->attached () || _arrange_selected_id.empty ()) { set_status ("selecione um clip no Arranjo primeiro.", true); return; }
	std::string err;
	if (!_daw->remove_clip (_arrange_selected_id, err)) { set_status (err, true); return; }
	_arrange_selected_id.clear ();
	refresh_arrange (); set_status ("clip apagado.");
}

void
MainWindow::on_arranger_clip_fade_toggle ()
{
	if (!_daw->attached () || _arrange_selected_id.empty ()) { set_status ("selecione um clip no Arranjo primeiro.", true); return; }
	std::string err;
	if (!_daw->set_region_fade (_arrange_selected_id, true, false, err)) { set_status (err, true); return; }
	refresh_arrange (); set_status ("fade in ativado no clip selecionado.");
}

void
MainWindow::on_arranger_import_audio ()
{
	if (!_daw->attached () || !_arrange_audio_track) { set_status ("abra uma sessão primeiro.", true); return; }
	const int chosen = _arrange_audio_track->get_active_row_number ();
	if (chosen < 0) { set_status ("crie ou selecione uma trilha de áudio primeiro.", true); return; }
	Gtk::FileChooserDialog choose (*this, "Importar arquivo de áudio", Gtk::FILE_CHOOSER_ACTION_OPEN);
	choose.add_button ("CANCELAR", Gtk::RESPONSE_CANCEL);
	choose.add_button ("IMPORTAR", Gtk::RESPONSE_OK);
	Glib::RefPtr<Gtk::FileFilter> filter = Gtk::FileFilter::create ();
	filter->set_name ("Áudio suportado pelo SPECTER");
	filter->add_mime_type ("audio/*"); filter->add_pattern ("*.wav"); filter->add_pattern ("*.flac"); filter->add_pattern ("*.aiff"); filter->add_pattern ("*.mp3"); filter->add_pattern ("*.ogg");
	choose.add_filter (filter);
	if (choose.run () != Gtk::RESPONSE_OK) { return; }
	const std::string path = choose.get_filename ();
	const std::vector<RouteStrip> ss = _daw->strips ();
	int audio_n = -1, route_idx = -1;
	for (size_t i = 0; i < ss.size (); ++i) {
		if (!ss[i].is_track || ss[i].is_midi || ss[i].is_master) { continue; }
		if (++audio_n == chosen) { route_idx = (int) i; break; }
	}
	if (route_idx < 0) { set_status ("trilha de áudio selecionada não existe mais.", true); return; }
	std::string err;
	if (!_daw->import_audio_clip (route_idx, path, err)) { set_status (err, true); return; }
	refresh_arrange (); set_status ("áudio importado como Region no cursor; nenhuma reprodução iniciada.");
}

void
MainWindow::on_piano_roll_open ()
{
	if (!_daw->attached () || _arrange_selected_id.empty ()) {
		set_status ("selecione um clip MIDI no Arranjo antes de abrir o Piano Roll.", true); return;
	}
	std::string err;
	std::vector<MidiNoteInfo> check = _daw->midi_notes (_arrange_selected_id, err);
	if (!err.empty ()) { set_status (err, true); return; }
	_piano_clip_id = _arrange_selected_id;
	_piano_selected_note = -1;
	if (_piano_window) {
		_piano_window->present ();
		if (_piano_canvas) { _piano_canvas->queue_draw (); }
		return;
	}

	_piano_window = new Gtk::Window;
	_piano_window->set_title ("SPECTER — Piano Roll");
	_piano_window->set_default_size (820, 520);
	_piano_window->set_transient_for (*this);
	_piano_window->property_destroy_with_parent () = true;
	cls (*_piano_window, "spook-window");
	Gtk::Box* root = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_VERTICAL, 7));
	root->set_border_width (10); cls (*root, "spook-root");
	Gtk::Box* head = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 8));
	head->pack_start (*strong ("PIANO ROLL · MIDI REAL"), false, false, 0);
	_piano_state = dim ("Clique num espaço para inserir uma nota · botão direito apaga · 16 beats visíveis");
	_piano_state->set_hexpand (true); head->pack_start (*_piano_state, true, true, 0);

	/* Barra de quantização e grade */
	Gtk::Box* qbar = Gtk::manage (new Gtk::Box (Gtk::ORIENTATION_HORIZONTAL, 4));
	qbar->pack_start (*dim ("Quant:"), false, false, 0);
	Gtk::Button* q_off = push ("OFF", nullptr);
	q_off->signal_clicked ().connect ([this] () { _piano_quantize = 0.0; if (_piano_window) { _piano_window->present (); if (_piano_canvas) { _piano_canvas->queue_draw (); } } });
	qbar->pack_start (*q_off, false, false, 0);
	Gtk::Button* q_1 = push ("1 beat", nullptr);
	q_1->signal_clicked ().connect ([this] () { _piano_quantize = 1.0; if (_piano_window) { _piano_window->present (); if (_piano_canvas) { _piano_canvas->queue_draw (); } } });
	qbar->pack_start (*q_1, false, false, 0);
	Gtk::Button* q_05 = push ("1/2", nullptr);
	q_05->signal_clicked ().connect ([this] () { _piano_quantize = 0.5; if (_piano_window) { _piano_window->present (); if (_piano_canvas) { _piano_canvas->queue_draw (); } } });
	qbar->pack_start (*q_05, false, false, 0);
	Gtk::Button* q_025 = push ("1/4", nullptr);
	q_025->signal_clicked ().connect ([this] () { _piano_quantize = 0.25; if (_piano_window) { _piano_window->present (); if (_piano_canvas) { _piano_canvas->queue_draw (); } } });
	qbar->pack_start (*q_025, false, false, 0);
	Gtk::Button* q_0125 = push ("1/8", nullptr);
	q_0125->signal_clicked ().connect ([this] () { _piano_quantize = 0.125; if (_piano_window) { _piano_window->present (); if (_piano_canvas) { _piano_canvas->queue_draw (); } } });
	qbar->pack_start (*q_0125, false, false, 0);
	Gtk::Label* qinfo = dim ("grade: 16 beats · vel: 100");
	qbar->pack_start (*qinfo, false, false, 0);

	/* Botões de velocity para a nota selecionada */
	Gtk::Button* vel_dec = push ("VEL -", nullptr);
	vel_dec->signal_clicked ().connect ([this] () {
		std::string err;
		std::vector<MidiNoteInfo> notes = _daw->midi_notes (_piano_clip_id, err);
		if (_piano_selected_note >= 0 && _piano_selected_note < (int) notes.size ()) {
			int nv = notes[_piano_selected_note].velocity - 1;
			if (nv < 1) nv = 1;
			if (!_daw->set_midi_note_velocity (_piano_clip_id, notes[_piano_selected_note].id, nv, err)) {
				set_status (err, true);
			} else {
				set_status ("velocidade da nota " + std::to_string (notes[_piano_selected_note].pitch) + " = " + std::to_string (nv));
			}
		} else {
			set_status ("selecione uma nota no piano roll primeiro.");
		}
	});
	qbar->pack_start (*vel_dec, false, false, 0);
	Gtk::Button* vel_inc = push ("VEL +", nullptr);
	vel_inc->signal_clicked ().connect ([this] () {
		std::string err;
		std::vector<MidiNoteInfo> notes = _daw->midi_notes (_piano_clip_id, err);
		if (_piano_selected_note >= 0 && _piano_selected_note < (int) notes.size ()) {
			int nv = notes[_piano_selected_note].velocity + 1;
			if (nv > 127) nv = 127;
			if (!_daw->set_midi_note_velocity (_piano_clip_id, notes[_piano_selected_note].id, nv, err)) {
				set_status (err, true);
			} else {
				set_status ("velocidade da nota " + std::to_string (notes[_piano_selected_note].pitch) + " = " + std::to_string (nv));
			}
		} else {
			set_status ("selecione uma nota no piano roll primeiro.");
		}
	});
	qbar->pack_start (*vel_inc, false, false, 0);
	head->pack_start (*qbar, false, false, 0);
	Gtk::Button* close = push ("FECHAR", nullptr);
	close->signal_clicked ().connect ([this] () { if (_piano_window) { _piano_window->hide (); } });
	head->pack_start (*close, false, false, 0); root->pack_start (*head, false, false, 0);
	_piano_canvas = Gtk::manage (new Gtk::DrawingArea);
	_piano_canvas->set_size_request (-1, 420); _piano_canvas->set_vexpand (true);
	cls (*_piano_canvas, "arrange-canvas");
	_piano_canvas->add_events (Gdk::BUTTON_PRESS_MASK | Gdk::BUTTON_RELEASE_MASK | Gdk::POINTER_MOTION_MASK);
	_piano_canvas->signal_draw ().connect ([this] (Cairo::RefPtr<Cairo::Context> const& cr) -> bool {
		const Gtk::Allocation a = _piano_canvas->get_allocation ();
		const double w = a.get_width (), h = a.get_height (), left = 66.0, top = 25.0;
		const int low = 48, rows = 24; /* C3 .. B4, duas oitavas úteis */
		const double row_h = std::max (12.0, (h - top) / rows), beat_w = std::max (15.0, (w - left) / 16.0);
		cr->set_source_rgb (0.025, 0.032, 0.045); cr->paint ();
		for (int r = 0; r < rows; ++r) {
			const int pitch = low + rows - 1 - r, pc = pitch % 12;
			const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
			const double y = top + r * row_h;
			cr->set_source_rgb (black ? 0.045 : 0.10, black ? 0.055 : 0.12, black ? 0.075 : 0.15);
			cr->rectangle (0, y, w, row_h - 1); cr->fill ();
			cr->set_source_rgb (black ? 0.15 : 0.26, black ? 0.18 : 0.30, black ? 0.23 : 0.37);
			cr->rectangle (0, y, left - 1, row_h - 1); cr->fill ();
			if (pc == 0) { cr->set_source_rgb (0.70, 0.76, 0.86); cr->set_font_size (10); cr->move_to (8, y + row_h - 4); cr->show_text (std::string ("C") + std::to_string (pitch / 12 - 1)); }
		}
		for (int b = 0; b <= 16; ++b) {
			const double x = left + b * beat_w;
			cr->set_source_rgba (0.25, 0.32, 0.43, b % 4 == 0 ? 0.85 : 0.38); cr->rectangle (x, 0, 1, h); cr->fill ();
			if (b < 16) { cr->set_source_rgb (0.48, 0.56, 0.68); cr->set_font_size (10); cr->move_to (x + 4, 17); cr->show_text (std::to_string (b + 1)); }
		}
		std::string note_err; const std::vector<MidiNoteInfo> notes = _daw->midi_notes (_piano_clip_id, note_err);
		for (size_t i = 0; i < notes.size (); ++i) {
			if (notes[i].pitch < low || notes[i].pitch >= low + rows) { continue; }
			const double x = left + notes[i].start_beats * beat_w;
			const double y = top + (low + rows - 1 - notes[i].pitch) * row_h + 2;
			const double nw = std::max (5.0, notes[i].length_beats * beat_w - 2);
			const bool sel = (int) i == _piano_selected_note;
			cr->set_source_rgba (1.0, 0.24, 0.55, sel ? 0.90 : 0.70); cr->rectangle (x, y, nw, row_h - 4); cr->fill ();
			cr->set_source_rgb (1.0, 0.75, 0.86); cr->set_line_width (sel ? 2 : 1); cr->rectangle (x + 1, y + 1, nw - 2, row_h - 6); cr->stroke ();
		}
		if (_piano_state) { _piano_state->set_text (note_err.empty () ? std::to_string ((long) notes.size ()) + " nota(s) · clique cria 1 beat · direito apaga" : note_err); }
		return true;
	});
	_piano_canvas->signal_button_press_event ().connect ([this] (GdkEventButton* ev) -> bool {
		if (!_daw->attached () || _piano_clip_id.empty () || ev->x < 66 || ev->y < 25) { return false; }
		const Gtk::Allocation a = _piano_canvas->get_allocation ();
		const int low = 48, rows = 24; const double top = 25.0, left = 66.0;
		const double row_h = std::max (12.0, ((double) a.get_height () - top) / rows), beat_w = std::max (15.0, ((double) a.get_width () - left) / 16.0);
		const int pitch = low + rows - 1 - (int) ((ev->y - top) / row_h);
		const double beat = std::max (0.0, std::floor ((ev->x - left) / beat_w));
		std::string err; std::vector<MidiNoteInfo> notes = _daw->midi_notes (_piano_clip_id, err);
		int hit = -1;
		for (size_t i = 0; i < notes.size (); ++i) {
			if (notes[i].pitch == pitch && beat >= notes[i].start_beats && beat < notes[i].start_beats + notes[i].length_beats) { hit = (int) i; break; }
		}
		if (ev->button == 3 && hit >= 0) {
			if (!_daw->remove_midi_note (_piano_clip_id, notes[(size_t) hit].id, err)) { set_status (err, true); }
			else { _piano_selected_note = -1; set_status ("nota MIDI apagada (Ctrl+Z restaura)."); }
		} else if (hit >= 0) {
			_piano_selected_note = hit;
			_piano_dragging = ev->button == 1;
			_piano_drag_resize = beat >= notes[(size_t) hit].start_beats + notes[(size_t) hit].length_beats - 0.35;
			_piano_drag_delta = beat - notes[(size_t) hit].start_beats;
			/* Mostrar velocity da nota selecionada */
			set_status ("nota selecionada: p" + std::to_string (notes[(size_t) hit].pitch) +
				" vel " + std::to_string (notes[(size_t) hit].velocity) +
				(_piano_drag_resize ? " · arraste a borda direita para redimensionar." : " · arraste para mover; snap de 1 beat."));
		} else if (ev->button == 1) {
			double qbeat = beat;
			if (_piano_quantize > 0.0 && _piano_quantize <= 1.0) {
				qbeat = std::floor (beat / _piano_quantize) * _piano_quantize;
			}
			if (!_daw->add_midi_note (_piano_clip_id, pitch, qbeat, 1.0, _piano_velocity, err)) { set_status (err, true); }
			else {
				_piano_selected_note = -1;
				if (_piano_quantize > 0.0) {
					set_status (std::string ("nota MIDI adicionada (quantizada para ") + std::to_string (_piano_quantize) + " beat; vel 100; Ctrl+Z desfaz).");
				} else {
					set_status ("nota MIDI adicionada (velocidade 100; Ctrl+Z desfaz).");
				}
			}
		}
		_piano_canvas->queue_draw (); refresh_arrange (); return true;
	});
	_piano_canvas->signal_motion_notify_event ().connect ([this] (GdkEventMotion* ev) -> bool {
		if (!_piano_dragging || !_daw->attached () || _piano_clip_id.empty () || !_piano_canvas) { return false; }
		const Gtk::Allocation a = _piano_canvas->get_allocation (); const double left = 66.0;
		const double beat_w = std::max (15.0, ((double) a.get_width () - left) / 16.0);
		const double beat = std::max (0.0, std::floor ((ev->x - left) / beat_w));
		std::string err; std::vector<MidiNoteInfo> notes = _daw->midi_notes (_piano_clip_id, err);
		if (_piano_selected_note < 0 || _piano_selected_note >= (int) notes.size ()) { _piano_dragging = false; return false; }
		bool ok = _piano_drag_resize
			? _daw->resize_midi_note (_piano_clip_id, notes[(size_t) _piano_selected_note].id, beat - notes[(size_t) _piano_selected_note].start_beats, err)
			: _daw->move_midi_note (_piano_clip_id, notes[(size_t) _piano_selected_note].id, beat - _piano_drag_delta, err);
		if (!ok && !err.empty ()) { set_status (err, true); }
		_piano_canvas->queue_draw (); refresh_arrange (); return true;
	});
	_piano_canvas->signal_button_release_event ().connect ([this] (GdkEventButton*) -> bool {
		if (_piano_dragging) { _piano_dragging = false; set_status ("nota MIDI atualizada (snap de 1 beat; Ctrl+Z desfaz)."); }
		return true;
	});
	root->pack_start (*_piano_canvas, true, true, 0);
	_piano_window->add (*root);
	_piano_window->signal_delete_event ().connect ([this] (GdkEventAny*) -> bool { if (_piano_window) { _piano_window->hide (); } return true; });
	_piano_window->show_all ();
}

void
MainWindow::refresh_arrange ()
{
	if (!_arrange_canvas) { return; }
	if (!_daw->attached ()) {
		if (_arrange_state) { _arrange_state->set_text ("abra uma sessão para criar seções."); }
		_arrange_canvas->set_size_request (-1, 420);
		_arrange_canvas->queue_draw (); return;
	}
	const std::vector<RouteStrip> ss = _daw->strips ();
	const std::vector<MarkerInfo> ms = _daw->markers ();
	const std::vector<ClipInfo> cs = _daw->clips ();
	int secoes = 0; for (size_t i = 0; i < ms.size (); ++i) { if (ms[i].kind == "REGIÃO") { ++secoes; } }

	/* calcula largura total do canvas baseada no fim da sessão */
	long long session_end_samples = 0;
	for (size_t i = 0; i < ms.size (); ++i) {
		if (ms[i].kind == "REGIÃO" && ms[i].end > session_end_samples) { session_end_samples = ms[i].end; }
	}
	for (size_t i = 0; i < cs.size (); ++i) {
		if (cs[i].end > session_end_samples) { session_end_samples = cs[i].end; }
	}
	if (session_end_samples == 0) { session_end_samples = (long long) (48000.0 * 60.0 * 4.0); }

	const double sr = _engine->session_sample_rate () > 0 ? _engine->session_sample_rate () : 48000.0;
	const double bpm = _daw->bpm () > 1.0 ? _daw->bpm () : 120.0;
	const int beats = _daw->meter_beats ();
	const double samples_bar = sr * (60.0 / bpm) * beats;
	const int visible_bars = _arrange_zoom ? (int) std::lround (_arrange_zoom->get_value ()) : 32;
	const int total_bars = std::max (visible_bars, (int) std::ceil ((double) session_end_samples / samples_bar));
	const double px_bar = std::max (10.0, 1920.0 / visible_bars);
	const int canvas_w = (int) (150.0 + total_bars * px_bar + 50.0);
	_arrange_canvas->set_size_request (canvas_w, 420);

	if (_arrange_midi_track) {
		const Glib::ustring anterior = _arrange_midi_track->get_active_text ();
		_arrange_midi_track->remove_all ();
		int ativo = -1, n = 0;
		for (size_t i = 0; i < ss.size (); ++i) {
			if (!ss[i].is_midi || ss[i].is_master) { continue; }
			_arrange_midi_track->append (ss[i].name);
			if (ss[i].name == anterior) { ativo = n; }
			++n;
		}
		if (ativo >= 0) { _arrange_midi_track->set_active (ativo); }
		else if (n > 0) { _arrange_midi_track->set_active (0); }
	}
	if (_arrange_audio_track) {
		const Glib::ustring anterior = _arrange_audio_track->get_active_text ();
		_arrange_audio_track->remove_all ();
		int ativo = -1, n = 0;
		for (size_t i = 0; i < ss.size (); ++i) {
			if (!ss[i].is_track || ss[i].is_midi || ss[i].is_master) { continue; }
			_arrange_audio_track->append (ss[i].name);
			if (ss[i].name == anterior) { ativo = n; }
			++n;
		}
		if (ativo >= 0) { _arrange_audio_track->set_active (ativo); }
		else if (n > 0) { _arrange_audio_track->set_active (0); }
	}
	{ bool still = false; for (auto const& c : cs) { if (c.id == _arrange_selected_id) { still = true; break; } } if (!still) { _arrange_selected_id.clear (); } }
	if (_arrange_state) {
		const int visible_bars = _arrange_zoom ? (int) std::lround (_arrange_zoom->get_value ()) : 32;
		_arrange_state->set_text (std::to_string ((long) ss.size ()) + " lanes · " + std::to_string ((long) cs.size ()) +
		                         " clips · " + std::to_string (secoes) + " seções · " + std::to_string (visible_bars) + " compassos visíveis · " + std::to_string ((int) _daw->bpm ()) + " BPM");
	}
	_arrange_canvas->queue_draw ();
}

/* ================================================== TRANSPORTE: ações / LCD */

void
MainWindow::refresh_transport ()
{
	const bool ok = _daw->attached ();

	/* Os strings do LCD só são refeitos quando a posição muda: em STOP o
	 * playhead fica parado e reconstruir/set_text a cada 500 ms só faria o
	 * GTK pedir relayout à toa. */
	const long long sp = ok ? _daw->position () : -1;
	if (sp != _lcd_pos) {
		_lcd_pos = sp;
		if (_lcd_bars)    { _lcd_bars->set_text (ok ? _daw->pos_bars () : "—"); }
		if (_lcd_time)    { _lcd_time->set_text (ok ? _daw->pos_time () : "—"); }
		if (_lcd_samples) { _lcd_samples->set_text (ok ? _daw->pos_samples () : "—"); }
	}

	if (_sig_label) {
		txt (_sig_label, ok ? (std::to_string (_daw->meter_beats ()) + "/" + std::to_string (_daw->meter_div ())) : "—");
	}

	if (_bpm_spin && ok && !_bpm_spin->has_focus ()) {
		const double b = _daw->bpm ();
		if (b >= 1.0 && std::abs (b - _bpm_spin->get_value ()) > 0.05) {
			_bpm_guard = true;
			_bpm_spin->set_value (b);
			_bpm_guard = false;
		}
	}

	_toggle_guard = true;
	if (_tb_loop)  { _tb_loop->set_active (ok && _daw->loop_active ()); }
	if (_tb_click) { _tb_click->set_active (ok && _daw->click_on ()); }
	_toggle_guard = false;

	if (_tn_rec) {
		Glib::RefPtr<Gtk::StyleContext> sc = _tn_rec->get_style_context ();
		sc->remove_class ("armed");
		if (ok && _daw->record_enabled ()) { sc->add_class ("armed"); }
	}

	if (_tn_motor) { txt (_tn_motor, _engine->engine_running () ? "MOTOR ■" : "MOTOR ▶"); }

	if (_tr_state) {
		std::string st = "NO SESSION";
		if (ok) {
			st = _daw->rolling () ? "PLAYING" : "STOPPED";
			if (_daw->record_enabled ()) { st += "  ·  REC"; }
			if (_daw->loop_active ())    { st += "  ·  LOOP"; }
		}
		txt (_tr_state, st);
	}
}

void
MainWindow::on_transport_play ()
{
	if (!_daw->attached ()) { set_status ("suba o motor e abra uma sessão primeiro.", true); return; }
	_daw->toggle_roll ();
	refresh_transport ();
}

void
MainWindow::on_transport_stop ()
{
	if (!_daw->attached ()) { return; }
	_daw->stop ();
	refresh_transport ();
}

void
MainWindow::on_transport_rec ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	const bool on = !_daw->record_enabled ();
	_daw->set_record_enabled (on);
	set_status (on ? "gravação ARMADA — arme trilhas no MIXER e dê play."
	               : "gravação desarmada.");
	refresh_transport ();
	refresh_mixer ();
}

void
MainWindow::on_transport_start () { if (_daw->attached ()) { _daw->goto_start (); refresh_transport (); } }
void
MainWindow::on_transport_end   () { if (_daw->attached ()) { _daw->goto_end ();   refresh_transport (); } }
void
MainWindow::on_rewind          () { if (_daw->attached ()) { _daw->rewind ();     refresh_transport (); } }
void
MainWindow::on_ffwd            () { if (_daw->attached ()) { _daw->ffwd ();       refresh_transport (); } }

void
MainWindow::on_loop ()
{
	if (_toggle_guard) { return; }
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	_daw->toggle_loop ();
	set_status (_daw->loop_active () ? "loop ligado (4 compassos a partir do cursor)." : "loop desligado.");
	refresh_transport ();
}

void
MainWindow::on_click ()
{
	if (_toggle_guard) { return; }
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	_daw->toggle_click ();
	set_status (std::string ("metrônomo ") + (_daw->click_on () ? "ligado" : "desligado"));
	refresh_transport ();
}


void
MainWindow::on_lyric ()
{
  // Lyric management using DAW core functions
  // TODO: implement lyric input dialog + LRC export
  (void) _daw;
}
void
MainWindow::on_marker_add ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	const std::string mn = _marker_name ? std::string (_marker_name->get_text ()) : std::string ();
	_daw->add_marker (mn);
	refresh_markers ();
	set_status ("marcador inserido no cursor.");
}

void
MainWindow::on_marker_remove ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	_daw->remove_marker_at_playhead ();
	refresh_markers ();
}

void
MainWindow::on_undo ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	_daw->undo ();
	refresh_routes (); refresh_markers (); refresh_mixer ();
	refresh_voice (); refresh_fx (); refresh_master ();
	set_status ("desfeito.");
}

void
MainWindow::on_redo ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	_daw->redo ();
	refresh_routes (); refresh_markers (); refresh_mixer ();
	refresh_voice (); refresh_fx (); refresh_master ();
	set_status ("refeito.");
}

void
MainWindow::on_save ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	std::string err;
	if (!_daw->save (err)) { set_status (err, true); return; }
	set_status ("sessão salva.");
}

void
MainWindow::on_panic ()
{
	if (_daw->attached ()) { _daw->midi_panic (); }
	set_status ("pânico: notas MIDI cortadas.");
}

void
MainWindow::on_bpm_apply ()
{
	if (_bpm_guard || !_daw->attached ()) { return; }
	std::string err;
	if (!_daw->set_bpm (_bpm_spin->get_value (), err)) { set_status (err, true); return; }
	char b[40];
	std::snprintf (b, sizeof (b), "BPM = %.1f", _bpm_spin->get_value ());
	set_status (b);
}

/* Atalhos no estilo Reaper. Não rouba tecla de quem está digitando. */
bool
MainWindow::on_key_press (GdkEventKey* event)
{
	if (!_daw->attached ()) { return false; }

	Gtk::Widget* f = get_focus ();
	if (dynamic_cast<Gtk::Entry*> (f) || dynamic_cast<Gtk::SpinButton*> (f) ||
	    dynamic_cast<Gtk::TextView*> (f) || dynamic_cast<Gtk::Scale*> (f) ||
	    dynamic_cast<Knob*> (f) ||
	    dynamic_cast<Gtk::TreeView*> (f)) {
		return false;
	}

	if (event->keyval == GDK_KEY_F2) {
		/* Logic/Studio One: F2 leva direto à Track List, onde todo nome é
		 * um campo editável. Sem seleção implícita para nunca renomear a faixa
		 * errada por acidente. */
		_nb->set_current_page (kTabSession);
		set_status ("Track List aberta — clique no nome da trilha e aperte Enter.");
		return true;
	}

	if (event->state & GDK_CONTROL_MASK) {
		switch (event->keyval) {
		case GDK_KEY_z: case GDK_KEY_Z: on_undo (); return true;
		case GDK_KEY_y: case GDK_KEY_Y: on_redo (); return true;
		case GDK_KEY_s: case GDK_KEY_S: on_save (); return true;
		default: break;
		}
		return false;
	}

	switch (event->keyval) {
	case GDK_KEY_space:  on_transport_play (); return true;
	case GDK_KEY_Home:   on_transport_start (); return true;
	case GDK_KEY_End:    on_transport_end (); return true;
	case GDK_KEY_Delete:
		/* Delete age conforme a seleção: com um clip selecionado no Arranjo
		 * apaga o CLIP; fora disso, o marcador no cursor (comportamento
		 * anterior). Antes apagava o marcador mesmo com o clip em foco. */
		if (_nb && _nb->get_current_page () == kTabArrange && !_arrange_selected_id.empty ()) { on_arranger_clip_delete (); }
		else { on_marker_remove (); }
		return true;
	case GDK_KEY_r: case GDK_KEY_R: on_transport_rec (); return true;
	case GDK_KEY_l: case GDK_KEY_L: on_loop (); return true;
	case GDK_KEY_m: case GDK_KEY_M: on_marker_add (); return true;
	default: break;
	}
	return false;
}

/* ================================================================== AÇÕES */

void
MainWindow::do_action (std::string const& id)
{
	if (id == "Transport/Play")            { on_transport_play (); }
	else if (id == "Transport/Stop")       { on_transport_stop (); }
	else if (id == "Transport/RecordArm")  { on_transport_rec (); }
	else if (id == "Transport/GotoStart")  { on_transport_start (); }
	else if (id == "Transport/GotoEnd")    { on_transport_end (); }
	else if (id == "Transport/Rewind")     { on_rewind (); }
	else if (id == "Transport/Forward")    { on_ffwd (); }
	else if (id == "Transport/Back1Bar")   { if (_daw->attached ()) { _daw->jump_bars (-1); refresh_transport (); } }
	else if (id == "Transport/Fwd1Bar")    { if (_daw->attached ()) { _daw->jump_bars (1);  refresh_transport (); } }
	else if (id == "Transport/Loop")       { on_loop (); }
	else if (id == "Transport/Click")      { on_click (); }
	else if (id == "Transport/MidiPanic")  { on_panic (); }
	else if (id == "Marker/Add")           { on_marker_add (); }
	else if (id == "Marker/RemoveAtCursor"){ on_marker_remove (); }
	else if (id == "Marker/Next")          { if (_daw->attached ()) { _daw->next_marker (); refresh_transport (); } }
	else if (id == "Marker/Prev")          { if (_daw->attached ()) { _daw->prev_marker (); refresh_transport (); } }
	else if (id == "Edit/Undo")            { on_undo (); }
	else if (id == "Edit/Redo")            { on_redo (); }
	else if (id == "Session/Save")         { on_save (); }
	else if (id == "Session/Open")         { _nb->set_current_page (kTabSession); }
	else if (id == "Arrange/Open")          { _nb->set_current_page (kTabArrange); }
	else if (id == "Arrange/AddSection")    { on_arranger_add (); }
	else if (id == "Arrange/AddMidiClip")   { on_arranger_midi_clip (); }
	else if (id == "Arrange/OpenPianoRoll")  { on_piano_roll_open (); }
	else if (id == "Arrange/ImportAudio")    { on_arranger_import_audio (); }
	else if (id == "Track/NewAudio")       { on_track_new (); }
	else if (id == "Track/NewMidi")        { on_track_new_midi (); }
	else if (id == "Track/Rename")         { _nb->set_current_page (kTabSession); set_status ("edite o nome na Track List e aperte Enter."); }
	else if (id == "Track/RemoveLast")     { on_track_remove (); }
	else if (id == "Mixer/ArmAll")         { if (_daw->attached ()) { _daw->arm_all (true);  refresh_mixer (); } }
	else if (id == "Mixer/DisarmAll")      { if (_daw->attached ()) { _daw->arm_all (false); refresh_mixer (); } }
	else if (id == "Mixer/ClearSolo")      { if (_daw->attached ()) { _daw->clear_solo (); refresh_mixer (); } }
	else if (id == "Mixer/ResetGains")     {
		if (!_daw->attached ()) { return; }
		std::vector<RouteStrip> ss = _daw->strips ();
		std::string err;
		for (size_t i = 0; i < ss.size (); ++i) { _daw->set_gain ((int) i, 0.0, err); }
		refresh_mixer ();
	}
	else if (id == "Engine/Start")         { on_start (); }
	else if (id == "Engine/Stop")          { on_stop (); }
	else if (id == "Plugins/Cache")        { on_plugins_cache (); }
	else if (id == "Plugins/FullScan")     { on_plugins_full (); }
	else if (id == "View/Log")             { _nb->set_current_page (kTabLog); }
	else { set_status ("ação desconhecida: " + id, true); }
}

Gtk::Widget*
MainWindow::build_actions_tab ()
{
	class Cols : public Gtk::TreeModel::ColumnRecord {
	  public:
		Cols () { add (id); add (desc); add (key); }
		Gtk::TreeModelColumn<Glib::ustring> id, desc, key;
	};
	static Cols cols;

	_actions.clear ();
	_actions.push_back (std::make_pair (std::string ("Transport/Play"),            std::string ("Transporte: tocar / pausar")));
	_actions.push_back (std::make_pair (std::string ("Transport/Stop"),            std::string ("Transporte: parar")));
	_actions.push_back (std::make_pair (std::string ("Transport/RecordArm"),       std::string ("Transporte: armar gravação")));
	_actions.push_back (std::make_pair (std::string ("Transport/GotoStart"),       std::string ("Transporte: ir ao início")));
	_actions.push_back (std::make_pair (std::string ("Transport/GotoEnd"),         std::string ("Transporte: ir ao fim")));
	_actions.push_back (std::make_pair (std::string ("Transport/Rewind"),          std::string ("Transporte: rebobinar")));
	_actions.push_back (std::make_pair (std::string ("Transport/Forward"),         std::string ("Transporte: avançar")));
	_actions.push_back (std::make_pair (std::string ("Transport/Back1Bar"),        std::string ("Transporte: voltar 1 compasso")));
	_actions.push_back (std::make_pair (std::string ("Transport/Fwd1Bar"),         std::string ("Transporte: avançar 1 compasso")));
	_actions.push_back (std::make_pair (std::string ("Transport/Loop"),            std::string ("Transporte: ligar/desligar loop")));
	_actions.push_back (std::make_pair (std::string ("Transport/Click"),           std::string ("Transporte: metrônomo (click)")));
	_actions.push_back (std::make_pair (std::string ("Transport/MidiPanic"),       std::string ("Transporte: pânico MIDI")));
	_actions.push_back (std::make_pair (std::string ("Marker/Add"),                std::string ("Marcador: inserir no cursor")));
	_actions.push_back (std::make_pair (std::string ("Marker/RemoveAtCursor"),     std::string ("Marcador: remover o do cursor")));
	_actions.push_back (std::make_pair (std::string ("Marker/Next"),               std::string ("Marcador: próximo")));
	_actions.push_back (std::make_pair (std::string ("Marker/Prev"),               std::string ("Marcador: anterior")));
	_actions.push_back (std::make_pair (std::string ("Edit/Undo"),                 std::string ("Edição: desfazer")));
	_actions.push_back (std::make_pair (std::string ("Edit/Redo"),                 std::string ("Edição: refazer")));
	_actions.push_back (std::make_pair (std::string ("Session/Save"),              std::string ("Sessão: salvar")));
	_actions.push_back (std::make_pair (std::string ("Session/Open"),              std::string ("Sessão: abrir a aba SESSÃO")));
	_actions.push_back (std::make_pair (std::string ("Arrange/Open"),               std::string ("Arranjo: abrir Arrange View")));
	_actions.push_back (std::make_pair (std::string ("Arrange/AddSection"),         std::string ("Arranjo: adicionar seção no cursor")));
	_actions.push_back (std::make_pair (std::string ("Arrange/AddMidiClip"),        std::string ("Arranjo: criar clip MIDI na trilha selecionada")));
	_actions.push_back (std::make_pair (std::string ("Arrange/OpenPianoRoll"),     std::string ("Arranjo: abrir Piano Roll do clip MIDI selecionado")));
	_actions.push_back (std::make_pair (std::string ("Arrange/ImportAudio"),       std::string ("Arranjo: importar arquivo como clip de áudio")));
	_actions.push_back (std::make_pair (std::string ("Track/NewAudio"),            std::string ("Trilha: nova trilha de áudio")));
	_actions.push_back (std::make_pair (std::string ("Track/NewMidi"),             std::string ("Trilha: nova trilha MIDI")));
	_actions.push_back (std::make_pair (std::string ("Track/Rename"),              std::string ("Trilha: abrir a Track List para renomear")));
	_actions.push_back (std::make_pair (std::string ("Track/RemoveLast"),          std::string ("Trilha: remover a última")));
	_actions.push_back (std::make_pair (std::string ("Mixer/ArmAll"),              std::string ("Mixer: armar todas as trilhas")));
	_actions.push_back (std::make_pair (std::string ("Mixer/DisarmAll"),           std::string ("Mixer: desarmar todas")));
	_actions.push_back (std::make_pair (std::string ("Mixer/ClearSolo"),           std::string ("Mixer: limpar solos")));
	_actions.push_back (std::make_pair (std::string ("Mixer/ResetGains"),          std::string ("Mixer: zerar todos os ganhos")));
	_actions.push_back (std::make_pair (std::string ("Engine/Start"),              std::string ("Motor: iniciar")));
	_actions.push_back (std::make_pair (std::string ("Engine/Stop"),               std::string ("Motor: parar")));
	_actions.push_back (std::make_pair (std::string ("Plugins/Cache"),             std::string ("Plugins: varrer o cache")));
	_actions.push_back (std::make_pair (std::string ("Plugins/FullScan"),          std::string ("Plugins: varredura completa")));
	_actions.push_back (std::make_pair (std::string ("View/Log"),                  std::string ("Ver: aba LOG")));

	/* atalho de teclado por id (coluna ATALHO, como na action list do Reaper) */
	struct { const char* id; const char* key; } atalhos[] = {
		{ "Transport/Play", "espaço" }, { "Transport/RecordArm", "R" },
		{ "Transport/Loop", "L" }, { "Marker/Add", "M" },
		{ "Marker/RemoveAtCursor", "Del" }, { "Transport/GotoStart", "Home" },
		{ "Transport/GotoEnd", "End" }, { "Track/Rename", "F2" },
		{ "Edit/Undo", "Ctrl+Z" }, { "Edit/Redo", "Ctrl+Y" }, { "Session/Save", "Ctrl+S" },
	};

	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);

	Gtk::Box* head = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	head->pack_start (*strong ("LISTA DE AÇÕES"), false, false, 0);
	_actions_filter = entry ("filtrar… (transporte, trilha, mixer, marcador…)");
	_actions_filter->set_hexpand (true);
	head->pack_start (*_actions_filter, true, true, 0);
	_actions_state = dim ("");
	head->pack_start (*_actions_state, false, false, 0);
	b->pack_start (*head, false, false, 0);
	b->pack_start (*dim ("Dois cliques (ou Enter na linha) executa. É a \"action list\" do Reaper — "
	                     "só com as ações que este painel controla de verdade."), false, false, 0);

	_actions_store = Gtk::ListStore::create (cols);
	for (size_t i = 0; i < _actions.size (); ++i) {
		Gtk::TreeModel::Row row = *_actions_store->append ();
		row[cols.id]   = _actions[i].first;
		row[cols.desc] = _actions[i].second;
		std::string k;
		for (size_t j = 0; j < sizeof (atalhos) / sizeof (atalhos[0]); ++j) {
			if (_actions[i].first == atalhos[j].id) { k = atalhos[j].key; break; }
		}
		row[cols.key] = k;
	}

	_actions_filter_model = Gtk::TreeModelFilter::create (_actions_store);
	_actions_filter_model->set_visible_func ([this] (Gtk::TreeModel::const_iterator const& it) -> bool {
		if (!_actions_filter) { return true; }
		const std::string q = Glib::ustring (_actions_filter->get_text ()).lowercase ();
		if (q.empty ()) { return true; }
		const Gtk::TreeModel::Row row = *it;
		std::string alvo = Glib::ustring (row[cols.id]).lowercase () + " " + Glib::ustring (row[cols.desc]).lowercase ();
		return alvo.find (q) != std::string::npos;
	});
	_actions_filter->signal_changed ().connect ([this] () { _actions_filter_model->refilter (); });

	_actions_view = Gtk::manage (new Gtk::TreeView (_actions_filter_model));
	cls (*_actions_view, "spook-actions");
	_actions_view->set_headers_visible (true);
	_actions_view->append_column ("AÇÃO (ID)", cols.id);
	_actions_view->append_column ("DESCRIÇÃO", cols.desc);
	_actions_view->append_column ("ATALHO", cols.key);
	_actions_view->set_tooltip_text ("Enter / duplo clique executa a ação");

	_actions_view->signal_row_activated ().connect ([this] (const Gtk::TreeModel::Path& path, Gtk::TreeViewColumn*) {
		Glib::RefPtr<Gtk::TreeModel> model = _actions_view->get_model ();
		Gtk::TreeModel::iterator it = model->get_iter (path);
		if (!it) { return; }
		const std::string id = Glib::ustring ((*it)[cols.id]);
		set_status ("ação: " + id);
		do_action (id);
	});

	Gtk::ScrolledWindow* sc = Gtk::manage (new Gtk::ScrolledWindow);
	sc->add (*_actions_view);
	sc->set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
	sc->set_vexpand (true);
	Gtk::Box* c = card ("");
	c->pack_start (*sc, true, true, 0);
	b->pack_start (*c, true, true, 0);

	if (_actions_state) { _actions_state->set_text (std::to_string ((long) _actions.size ()) + " ações"); }

	return b;
}

/* --------------------------------------------------------- MARCADORES (UI) */

void
MainWindow::refresh_markers ()
{
	if (!_marker_box) { return; }
	clear (*_marker_box);

	if (!_daw->attached ()) {
		_marker_box->pack_start (*dim ("(sem sessão)"), false, false, 0);
		if (_marker_count) { _marker_count->set_text ("—"); }
		_marker_box->show_all ();
		return;
	}

	const std::vector<MarkerInfo> ms = _daw->markers ();
	if (_marker_count) {
		_marker_count->set_text (std::to_string ((long) ms.size ()) + (ms.size () == 1 ? " local" : " locais"));
	}

	if (ms.empty ()) {
		_marker_box->pack_start (*dim ("(nenhum marcador — use MARCADOR ou a tecla M)"), false, false, 0);
	}

	const long sr = _engine->session_sample_rate ();
	const double sr_d = sr > 0 ? (double) sr : 48000.0;

	for (size_t i = 0; i < ms.size (); ++i) {
		Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 8);
		cls (*row, "spook-mark-row");

		Gtk::Label* k = label (ms[i].kind, "spook-mark-kind");
		if (ms[i].kind == "LOOP")   { cls (*k, "loop"); }
		if (ms[i].kind == "REGIÃO") { cls (*k, "range"); }
		k->set_size_request (58, -1);
		row->pack_start (*k, false, false, 0);

		long long seg = (long long) ((double) ms[i].start / sr_d);
		char tbuf[32];
		std::snprintf (tbuf, sizeof (tbuf), "%02lld:%02lld:%02lld",
		               seg / 3600, (seg / 60) % 60, seg % 60);
		Gtk::Label* p = label (tbuf, "spook-mark-pos");
		p->set_size_request (72, -1);
		row->pack_start (*p, false, false, 0);

		row->pack_start (*label (ms[i].name.empty () ? "(sem nome)" : ms[i].name, "spook-mark-name"), true, true, 0);

		Gtk::Button* go = Gtk::manage (new Gtk::Button ("▶"));
		cls (*go, "spook-go");
		go->set_tooltip_text ("ir para este local");
		go->set_valign (Gtk::ALIGN_CENTER);
		const long long alvo = ms[i].start;
		go->signal_clicked ().connect ([this, alvo] () { _daw->locate (alvo); refresh_transport (); });
		row->pack_start (*go, false, false, 0);

		_marker_box->pack_start (*row, false, false, 0);
	}
	_marker_box->show_all ();
}

/* ------------------------------------------------------------------ ENGINE */

Gtk::Widget*
MainWindow::build_engine_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 10, 12);

	Gtk::Box* c1 = card ("BACKEND & DISPOSITIVO");
	Gtk::Grid* g = Gtk::manage (new Gtk::Grid);
	g->set_row_spacing (8);
	g->set_column_spacing (12);

	int r = 0;
	g->attach (*strong ("Backend"), 0, r, 1, 1);
	_backend_combo = combo ();
	_backend_combo->set_hexpand (true);
	_backend_combo->signal_changed ().connect (sigc::mem_fun (*this, &MainWindow::on_backend_changed));
	g->attach (*_backend_combo, 1, r++, 1, 1);

	g->attach (*strong ("Dispositivo"), 0, r, 1, 1);
	_device_entry = entry ("vazio = default do backend");
	_device_entry->set_hexpand (true);
	g->attach (*_device_entry, 1, r++, 1, 1);

	/* Cartões ALSA: clicar copia o nome EXATO do cartão para o campo
	 * Dispositivo (o backend ALSA casa por nome bonito — "Scarlett Solo 4th
	 * Gen" — e não por "hw:2"; ver devicelist.cc do Ardour). */
	g->attach (*strong ("Cartões ALSA"), 0, r, 1, 1);
	_device_combo = combo ();
	_device_combo->set_hexpand (true);
	_device_combo->set_tooltip_text ("clique num cartão para copiar o nome para Dispositivo "
	                                 "(o backend ALSA espera o nome, não hw:N)");
	_device_combo->signal_changed ().connect (sigc::mem_fun (*this, &MainWindow::on_device_card_pick));
	g->attach (*_device_combo, 1, r++, 1, 1);
	c1->pack_start (*g, false, false, 0);

	Gtk::Box* btns = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_btn_start = push ("▶  INICIAR MOTOR", "cyan");
	_btn_start->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_start));
	_btn_stop2 = push ("■  PARAR", nullptr);
	_btn_stop2->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_stop));
	btns->pack_start (*_btn_start, false, false, 0);
	btns->pack_start (*_btn_stop2, false, false, 0);
	c1->pack_start (*btns, false, false, 0);
	c1->pack_start (*dim ("O backend \"None (Dummy)\" é o modo seguro: sobe o motor e processa "
	                      "silêncio, sem abrir dispositivo de som. O padrão é o \"JACK/Pipewire\", "
	                      "que grava e reproduz de verdade."), false, false, 0);
	b->pack_start (*c1, false, false, 0);

	Gtk::Box* c2 = card ("ESTADO DO MOTOR");
	Gtk::Box* leds = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_eng_led_init = led ("CORE", "off");
	_eng_led_back = led ("BACKEND", "off");
	_eng_led_run  = led ("MOTOR", "off");
	leds->pack_start (*_eng_led_init, false, false, 0);
	leds->pack_start (*_eng_led_back, false, false, 0);
	leds->pack_start (*_eng_led_run, false, false, 0);
	c2->pack_start (*leds, false, false, 0);
	_engine_state = strong ("parado.");
	c2->pack_start (*_engine_state, false, false, 0);
	b->pack_start (*c2, false, false, 0);

	/* monitor do sistema (dados reais): CPU e memória do Arch, cartões ALSA */
	Gtk::Box* c3 = card ("MONITOR DO SISTEMA");
	Gtk::Box* m = box (Gtk::ORIENTATION_VERTICAL, 6);
	m->pack_start (*meter_row ("CPU", &_eng_cpu_bar, &_eng_cpu_val), false, false, 0);
	m->pack_start (*meter_row ("MEMÓRIA", &_eng_mem_bar, &_eng_mem_val), false, false, 0);
	c3->pack_start (*m, false, false, 0);

	Gtk::Box* cds = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	cds->pack_start (*label ("CARTÕES ALSA", "spook-ruler"), false, false, 0);
	_eng_cards = label ("—", "spook-cyan");
	cds->pack_start (*_eng_cards, false, false, 0);
	c3->pack_start (*cds, false, false, 0);
	b->pack_start (*c3, false, false, 0);

	b->pack_start (*Gtk::manage (new Gtk::Label ("")), true, true, 0);
	return b;
}

void
MainWindow::on_backend_changed ()
{
	set_status ("backend selecionado: " + _backend_combo->get_active_text ());
}

/* Cartões ALSA do sistema (mesma fonte do painel SCARLETT: snd_ctl). O nome
 * bonito ("Scarlett Solo 4th Gen") é o que o enumerador do backend ALSA do
 * Ardour usa como chave — "hw:N" NÃO funciona (ver devicelist.cc: o mapa é
 * {nome_do_cartao => hw:CARD,N}). */
void
MainWindow::refresh_device_cards ()
{
	if (!_device_combo) { return; }
	std::vector<AlsaMixer::Card> cs = AlsaMixer::cards ();
	_device_combo->remove_all ();
	for (size_t i = 0; i < cs.size (); ++i) {
		_device_combo->append (cs[i].name);
	}
	_device_combo->set_active (-1); /* nenhum selecionado: não mexe no entry */
}

void
MainWindow::on_device_card_pick ()
{
	const std::string t = _device_combo->get_active_text ();
	if (!t.empty () && _device_entry && _device_entry->get_text () != t) {
		_device_entry->set_text (t);
	}
}

/* Ao trocar de aba, preenche o que ainda estiver vazio: o mixer, a lista de
 * cartões do mixer de hardware (leitura ALSA, instantânea) e o catálogo de
 * plugins (só cache). Assim a janela já mostra conteúdo sem obrigar a clicar. */
void
MainWindow::on_switch_page (Gtk::Widget* page, guint page_num)
{
	(void) page;

	switch ((int) page_num) {
	case kTabArrange:                         /* ARRANJO */
		refresh_arrange ();
		/* Foco no canvas, não no campo "Intro": senão Espaço, R, L e M
		 * vão para o texto em vez de controlar o transporte. Idle porque
		 * durante o switch-page a página ainda não está mapeada. */
		if (_arrange_canvas) {
			Glib::signal_idle ().connect_once ([this] () {
				if (_arrange_canvas && _nb && _nb->get_current_page () == kTabArrange) { _arrange_canvas->grab_focus (); }
			});
		}
		break;
	case kTabMixer:                           /* MIXER */
		refresh_mixer ();
		break;
	case kTabVoice:                           /* VOZ */
		refresh_voice ();
		break;
	case kTabFx:                              /* FX */
		refresh_fx ();
		break;
	case kTabMaster:                          /* MASTER */
		refresh_master ();
		break;
	case kTabSession:                         /* PROJETO */
		refresh_routes ();
		refresh_markers ();
		break;
	case kTabActions:                         /* AÇÕES */
		if (_actions_filter_model) { _actions_filter_model->refilter (); }
		break;
	case kTabEngine:                          /* ENGINE */
		refresh_device_cards ();
		break;
	case kTabScarlett:                        /* SCARLETT */
		if (_card_combo && _card_combo->get_active_row_number () < 0 && _ctls.empty ()) {
			on_scarlett_scan ();
		}
		break;
	case kTabPlugins:                         /* PLUGINS */
		if (_plugins && plugin_list ().empty ()) { on_plugins_cache (); }
		break;
	default:
		break;
	}
}

void
MainWindow::on_start ()
{
	std::string err;
	const std::string be = _backend_combo->get_active_text ();
	const std::string dev = _device_entry->get_text ();

	if (!_engine->select_backend (be, dev, err)) { set_status (err, true); return; }
	if (!_engine->start_engine (err))            { set_status (err, true); return; }

	_engine_state->set_text ("no ar: " + _engine->backend_name ()
	                         + "  @ " + std::to_string ((long) _engine->sample_rate ()) + " Hz");
	set_status ("motor no ar com backend \"" + _engine->backend_name () + "\".");
	update_engine_visuals ();
	refresh_transport ();
}

void
MainWindow::on_stop ()
{
	_engine->stop_engine ();
	sync_daw ();
	_engine_state->set_text ("parado.");
	set_status ("motor parado.");
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	update_engine_visuals ();
}

/* ----------------------------------------------------------------- SESSÃO */

Gtk::Widget*
MainWindow::build_session_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 10, 12);

	Gtk::Box* c1 = card ("SESSÃO");
	Gtk::Grid* g = Gtk::manage (new Gtk::Grid);
	g->set_row_spacing (8);
	g->set_column_spacing (12);
	int r = 0;
	g->attach (*strong ("Diretório"), 0, r, 1, 1);
	_sess_dir = entry ();
	_sess_dir->set_hexpand (true);
	g->attach (*_sess_dir, 1, r++, 1, 1);
	g->attach (*strong ("Nome"), 0, r, 1, 1);
	_sess_name = entry ("sessao");
	_sess_name->set_text ("sessao");
	_sess_name->set_hexpand (true);
	g->attach (*_sess_name, 1, r++, 1, 1);
	c1->pack_start (*g, false, false, 0);

	Gtk::Box* btns = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_btn_sess_open = push ("◆  ABRIR / CRIAR", "accent");
	_btn_sess_open->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_session_open));
	_btn_sess_close = push ("FECHAR", nullptr);
	_btn_sess_close->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_session_close));
	btns->pack_start (*_btn_sess_open, false, false, 0);
	btns->pack_start (*_btn_sess_close, false, false, 0);
	c1->pack_start (*btns, false, false, 0);
	c1->pack_start (*dim ("Para CRIAR, o diretório não pode existir — o SPECTER cria tudo dentro "
	                      "(interchange/, peaks/, plugins/)."), false, false, 0);
	_sess_state = dim ("nenhuma sessão aberta.");
	c1->pack_start (*_sess_state, false, false, 0);
	b->pack_start (*c1, false, false, 0);

	Gtk::Box* c2 = card ("TRILHAS");
	Gtk::Box* trk = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_track_name = entry ("nome da trilha");
	_track_name->set_text ("Trilha 1");
	_track_name->set_hexpand (true);
	_btn_track = push ("+  ÁUDIO", "cyan");
	_btn_track->set_tooltip_text ("nova trilha de áudio");
	_btn_track->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_track_new));
	_btn_track_midi = push ("+  MIDI", nullptr);
	_btn_track_midi->set_tooltip_text ("nova trilha MIDI (recebe o mesmo nome)");
	_btn_track_midi->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_track_new_midi));
	_btn_track_rm = push ("REMOVER ÚLTIMA", "danger");
	_btn_track_rm->set_tooltip_text ("apaga a última rota que não é o master");
	_btn_track_rm->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_track_remove));
	trk->pack_start (*_track_name, true, true, 0);
	trk->pack_start (*_btn_track, false, false, 0);
	trk->pack_start (*_btn_track_midi, false, false, 0);
	trk->pack_start (*_btn_track_rm, false, false, 0);
	c2->pack_start (*trk, false, false, 0);
	b->pack_start (*c2, false, false, 0);

	/* MARCADORES & REGIÕES (os \"locais\" da sessão) */
	Gtk::Box* cm = card ("MARCADORES & REGIÕES");
	Gtk::Box* mrow = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_marker_name = entry ("nome do marcador");
	_marker_name->set_text ("Marcador");
	_marker_name->set_hexpand (true);
	Gtk::Button* madd = push ("+  MARCADOR", "accent");
	madd->set_tooltip_text ("inserir no cursor (tecla M)");
	madd->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_marker_add));
	Gtk::Button* mrem = push ("REMOVER @ CURSOR", nullptr);
	mrem->set_tooltip_text ("apaga o marcador que estiver sob o cursor");
	mrem->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_marker_remove));
	mrow->pack_start (*_marker_name, true, true, 0);
	mrow->pack_start (*madd, false, false, 0);
	mrow->pack_start (*mrem, false, false, 0);
	cm->pack_start (*mrow, false, false, 0);
	_marker_count = dim ("—");
	cm->pack_start (*_marker_count, false, false, 0);
	_marker_box = box (Gtk::ORIENTATION_VERTICAL, 0);
	cm->pack_start (*scrolled (*_marker_box), true, true, 0);
	b->pack_start (*cm, true, true, 0);

	/* rotas como "channel strip" horizontal (nome + índice) */
	Gtk::Box* cr = card ("ROTAS DA SESSÃO");
	_routes_count = dim ("0");
	cr->pack_start (*_routes_count, false, false, 0);
	_routes = box (Gtk::ORIENTATION_VERTICAL, 0);
	cr->pack_start (*scrolled (*_routes), true, true, 0);
	b->pack_start (*cr, true, true, 0);
	return b;
}

void
MainWindow::on_session_open ()
{
	std::string err;
	if (!_engine->engine_running ()) {
		set_status ("suba o motor primeiro (aba ENGINE ou ▶ na barra de transporte).", true);
		return;
	}
	if (!_engine->open_session (_sess_dir->get_text (), _sess_name->get_text (), err)) {
		/* open_session() FECHA a sessao atual antes de tentar a nova: se a
		 * abertura falhar, a sessao antiga ja foi deletada e o Daw continua
		 * apontando para ela (use-after-free no proximo acesso). Religar o
		 * Daw ao estado real (nenhuma sessao) antes de voltar. */
		sync_daw ();
		refresh_routes ();
		refresh_markers ();
		refresh_mixer ();
		refresh_voice ();
		refresh_fx ();
		refresh_master ();
		refresh_transport ();
		_sess_state->set_text ("nenhuma sessão aberta.");
		update_engine_visuals ();
		set_status (err, true);
		return;
	}
	_sess_state->set_text ("sessão \"" + _engine->session_name () + "\" @ "
	                       + std::to_string ((long) _engine->session_sample_rate ()) + " Hz");
	sync_daw ();
	refresh_routes ();
	refresh_markers ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	set_status ("sessão aberta — transporte e mixer liberados.");
	update_engine_visuals ();
}

void
MainWindow::on_session_close ()
{
	_engine->close_session ();
	sync_daw ();
	_sess_state->set_text ("nenhuma sessão aberta.");
	refresh_routes ();
	refresh_markers ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	set_status ("sessão fechada.");
	update_engine_visuals ();
}

void
MainWindow::on_track_new ()
{
	if (!_engine->session_open ()) { set_status ("nenhuma sessão aberta.", true); return; }
	std::vector<std::string> made = _engine->add_audio_track (_track_name->get_text ());
	sync_daw ();
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	set_status ("trilhas de áudio criadas: " + std::to_string ((long) made.size ()));
}

void
MainWindow::on_template_metal ()
{
	if (!_daw->attached ()) { set_status ("abra uma sessão primeiro.", true); return; }
	/* Item 17: template metal — cria trilhas e aplica cadeias. */
	std::string err;
	std::vector<std::string> names;
	/* Bateria: trilha MIDI */
	names = _daw->new_midi_track ("Bateria");
	if (names.empty ()) { set_status ("falha ao criar Bateria", true); return; }
	/* Guitarra: trilha de áudio + cadeia (a-comp + a-eq) */
	names = _daw->new_audio_track ("Guitarra", 2);
	if (names.empty ()) { set_status ("falha ao criar Guitarra", true); return; }
	if (!fx::add (_engine->session (), "Guitarra", "urn:ardour:a-comp", err)) { set_status (err, true); }
	if (!fx::add (_engine->session (), "Guitarra", "urn:ardour:a-eq", err)) { set_status (err, true); }
	/* Baixo: trilha de áudio + cadeia (a-comp) */
	names = _daw->new_audio_track ("Baixo", 2);
	if (names.empty ()) { set_status ("falha ao criar Baixo", true); return; }
	if (!fx::add (_engine->session (), "Baixo", "urn:ardour:a-comp", err)) { set_status (err, true); }
	/* Voz: trilha de áudio + cadeia (a-comp + a-eq) */
	names = _daw->new_audio_track ("Voz", 2);
	if (names.empty ()) { set_status ("falha ao criar Voz", true); return; }
	if (!fx::add (_engine->session (), "Voz", "urn:ardour:a-comp", err)) { set_status (err, true); }
	if (!fx::add (_engine->session (), "Voz", "urn:ardour:a-eq", err)) { set_status (err, true); }
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	set_status ("template metal criado: Bateria, Guitarra, Baixo, Voz.");
}

void
MainWindow::on_track_new_midi ()
{
	if (!_daw->attached ()) { set_status ("nenhuma sessão aberta.", true); return; }
	std::string n = _track_name ? std::string (_track_name->get_text ()) : std::string ();
	if (n.empty ()) { n = "MIDI"; }
	const std::vector<std::string> made = _daw->new_midi_track (n);
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	set_status (made.empty () ? std::string ("não deu para criar a trilha MIDI.")
	                          : ("trilha MIDI criada: " + made[0]));
}

void
MainWindow::on_route_rename (int idx, Gtk::Entry* input)
{
	if (!_daw->attached () || !input) { return; }
	const std::string pedido = input->get_text ();
	std::string err;
	if (!_daw->rename_route (idx, pedido, err)) {
		set_status ("não renomeou: " + err, true);
		const std::vector<std::string> nomes = _daw->route_names ();
		if (idx >= 0 && (size_t) idx < nomes.size ()) { input->set_text (nomes[(size_t) idx]); }
		return;
	}
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	set_status ("trilha renomeada para \"" + pedido + "\".");
}

void
MainWindow::on_route_duplicate (int idx)
{
	if (!_daw->attached ()) { set_status ("nenhuma sessão aberta.", true); return; }
	std::string err;
	if (!_daw->duplicate_route (idx, err)) { set_status ("não duplicou: " + err, true); return; }
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	set_status ("trilha duplicada — conteúdo não é copiado nesta fase; mix e propriedades sim.");
}

void
MainWindow::on_route_color (int idx, Gdk::RGBA const& color)
{
	if (!_daw->attached ()) { return; }
	auto byte = [] (double v) -> unsigned int {
		if (v < 0.0) { v = 0.0; }
		if (v > 1.0) { v = 1.0; }
		return (unsigned int) std::lround (v * 255.0);
	};
	const unsigned int rgba = (byte (color.get_red ()) << 24) |
	                          (byte (color.get_green ()) << 16) |
	                          (byte (color.get_blue ()) << 8) |
	                           byte (color.get_alpha ());
	std::string err;
	if (!_daw->set_route_color (idx, rgba, err)) { set_status (err, true); return; }
	set_status ("cor da trilha alterada.");
}

void
MainWindow::on_track_remove ()
{
	if (!_daw->attached ()) { set_status ("nenhuma sessão aberta.", true); return; }
	const std::vector<RouteStrip> ss = _daw->strips ();
	int alvo = -1;
	for (size_t i = 0; i < ss.size (); ++i) {
		if (!ss[i].is_master) { alvo = (int) i; }
	}
	if (alvo < 0) { set_status ("nenhuma rota para remover.", true); return; }
	const std::string nm = ss[(size_t) alvo].name;
	std::string err;
	if (!_daw->remove_route (alvo, err)) { set_status (err, true); return; }
	refresh_routes ();
	refresh_mixer ();
	refresh_voice ();
	refresh_fx ();
	refresh_master ();
	refresh_transport ();
	set_status ("rota removida: " + nm);
}

void
MainWindow::on_track_input (int idx, Gtk::ComboBoxText* combo)
{
	if (!_daw->attached () || !combo) { return; }
	const int active = combo->get_active_row_number (); /* 0 = (sem entrada) */
	std::string err;
	if (!_daw->set_track_input (idx, active - 1, err)) {
		set_status ("entrada: " + err, true);
		return;
	}
	set_status (active <= 0 ? "entrada desconectada." : ("entrada definida: " + std::string (combo->get_active_text ())));
	refresh_mixer ();
}

void
MainWindow::on_track_monitor (int idx)
{
	if (!_daw->attached ()) { return; }
	const std::vector<RouteStrip> ss = _daw->strips ();
	int cur = 0;
	if (idx >= 0 && (size_t) idx < ss.size ()) { cur = ss[(size_t) idx].monitor; }
	const int next = (cur + 1) % 3;
	std::string err;
	if (!_daw->set_track_monitoring (idx, next, err)) {
		set_status ("monitoração: " + err, true);
		return;
	}
}

void
MainWindow::on_add_plugin (int idx)
{
	if (!_daw->attached ()) { set_status ("nenhuma sessao aberta.", true); return; }

	if (plugin_list ().empty ()) { plugins_from_cache (); }

	Gtk::Dialog d ("Inserir plugin", *this, true);
	Gtk::ComboBoxText cb;
	for (auto const& p : plugin_list ()) {
		if (p.type == "LV2") { cb.append (p.unique_id, p.name); }
	}
	d.get_content_area ()->pack_start (cb, false, false, 8);
	d.add_button ("CANCELAR", Gtk::RESPONSE_CANCEL);
	d.add_button ("INSERIR", Gtk::RESPONSE_OK);
	d.show_all_children ();
	if (d.run () != Gtk::RESPONSE_OK || cb.get_active_id ().empty ()) { return; }

	std::string err;
	if (!add_plugin (idx, cb.get_active_id (), err)) { set_status (err, true); return; }
	set_status ("plugin inserido.");
}

void
MainWindow::on_export_master ()
{
	if (!_daw->attached ()) { set_status ("nenhuma sessão aberta.", true); return; }
	/* Mapa índice do combo -> UUID do ExportPreset do libardour */
	static const char* presets[] = {
		"75969a1c-3133-4694-864b-a1fa50e43348", /* WAV @ session-rate */
		"e379c6d0-9761-413a-86fd-91bf19655dbd", /* FLAC */
		"568b42e6-4436-40d6-b2db-a26dd0029d0f", /* mp3 */
		"a83019f9-858e-4b69-8cc2-8d0487003d14", /* Ogg/Vorbis */
	};
	const int sel = _export_fmt ? _export_fmt->get_active_row_number () : 0;
	const std::string pset = (sel >= 0 && sel < 4) ? presets[sel] : presets[0];
	std::string fmt_name = "WAV";
	if (_export_fmt) {
		const Glib::ustring t = _export_fmt->get_active_text ();
		if (!t.empty ()) { fmt_name = t; }
	}

	set_status ("exportando o master (" + fmt_name + ")... a interface pode congelar por instantes.");
	while (Gtk::Main::events_pending ()) { Gtk::Main::iteration (); }
	std::string path;
	std::string err;
	if (!_daw->export_master (pset, "", "", path, err)) {
		set_status ("exportação falhou: " + err, true);
		return;
	}
	set_status ("master exportado: " + path);
	Gtk::MessageDialog d (*this, "Master exportado", false, Gtk::MESSAGE_INFO, Gtk::BUTTONS_OK, true);
	d.set_secondary_text (fmt_name + ":\n" + path);
	d.run ();
}

void
MainWindow::refresh_routes ()
{
	clear (*_routes);
	std::vector<std::string> rs = _engine->route_names ();
	if (_routes_count) {
		_routes_count->set_text (std::to_string ((long) rs.size ()) + " rotas");
	}
	if (rs.empty ()) {
		Gtk::Label* e = label ("(sem rotas — abra uma sessão e crie uma trilha)", "spook-empty");
		e->set_margin_top (6);
		_routes->pack_start (*e, false, false, 0);
	} else {
		const std::vector<RouteStrip> ss = _daw->attached () ? _daw->strips () : std::vector<RouteStrip> ();
		for (size_t i = 0; i < rs.size (); ++i) {
			Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 8);
			cls (*row, "spook-row");
			char idx[8];
			std::snprintf (idx, sizeof (idx), "%02zu", i + 1);
			Gtk::Label* n = label (idx, "spook-row-idx");
			n->set_size_request (24, -1);
			row->pack_start (*n, false, false, 0);

			/* Studio One Track List / Logic Inspector: o nome é sempre visível
			 * e editável aqui, não só no campo de criação. */
			Gtk::Entry* nome = entry ();
			cls (*nome, "route-name-entry");
			nome->set_text (rs[i]);
			const bool master = i < ss.size () && ss[i].is_master;
			nome->set_editable (!master);
			nome->set_tooltip_text (master ? "canal master" : "clique, edite e aperte Enter");
			row->pack_start (*nome, true, true, 0);
			if (!master) {
				nome->signal_activate ().connect ([this, i, nome] () { on_route_rename ((int) i, nome); });
				nome->signal_focus_out_event ().connect ([this, i, nome] (GdkEventFocus*) {
					on_route_rename ((int) i, nome); return false;
				});
				Gtk::Button* dup = push ("DUP", nullptr);
				dup->set_tooltip_text ("duplicar trilha e seu estado de mix (Studio One)");
				dup->signal_clicked ().connect ([this, i] () { on_route_duplicate ((int) i); });
				row->pack_start (*dup, false, false, 0);
			}
			row->pack_start (*label (master ? "MASTER" : (i < ss.size () && ss[i].is_midi ? "MIDI" : "AUDIO"), "spook-strip-unit"), false, false, 0);
			_routes->pack_start (*row, false, false, 0);
		}
	}
	_routes->show_all ();
}

/* ------------------------------------------------- Scarlett: nomes e ordem
 *
 * Os controles do driver scarlett2 têm nomes crus de ALSA (ex.: "Mix A Input
 * 01 Playback Volume", "Line In 2 Air Capture Enum"). Aqui eles viram rótulos
 * legíveis e ganham ORDEM de utilidade — entrada e monitoração na frente, que
 * é o que o usuário procura primeiro. O nome cru fica no tooltip, e o filtro
 * casa com os dois.
 */
namespace {

struct Rotulo { const char* cru; const char* bom; const char* ajuda; };

const Rotulo kScarlettDicas[] = {
	{ "Direct Monitor Playback Switch", "MONITOR DIRETO",
	  "Ouve a entrada direto na saída, sem passar pelo PC (latência zero)." },
	{ "Line In 1 Level Capture Enum", "ENTRADA 1 · Inst/Line",
	  "Nível da entrada 1 (jack 1/4\"): Line para linha; Inst para instrumento (guitarra/baixo)." },
	{ "Line In 2 Air Capture Enum", "ENTRADA 2 · AIR",
	  "AIR do pré da entrada 2 (mic XLR): Presence ou Presence+Drive — dá brilho ao vocal." },
	{ "Line In 2 Phantom Power Capture Switch", "ENTRADA 2 · 48V PHANTOM",
	  "Alimentação 48V para microfone condensador (entrada 2/XLR)." },
	{ "PCM Input Capture Switch", "MIXER · som do PC (PCM)",
	  "Deixa o som que vem do PC entrar no mixer interno (monitoração)." },
	{ "Sync Status", "SINCRONIA (relógio)",
	  "Clock da placa — 'Locked' = travado no relógio do PC." },
};

std::string
scarlett_pretty (std::string const& cru)
{
	for (const Rotulo& r : kScarlettDicas) {
		if (cru == r.cru) { return r.bom; }
	}
	/* "Analogue Output 01 Playback Enum" -> "SAÍDA ANALÓGICA 1 · fonte" */
	if (cru.compare (0, 16, "Analogue Output ") == 0) {
		return "SAÍDA ANALÓGICA " + std::to_string (std::atoi (cru.c_str () + 16)) + " · fonte";
	}
	/* "PCM 02 Capture Enum" -> "USB → PC · PCM 2 · fonte" */
	if (cru.compare (0, 4, "PCM ") == 0 && cru.find ("Capture Enum") != std::string::npos) {
		return "USB → PC · PCM " + std::to_string (std::atoi (cru.c_str () + 4)) + " · fonte";
	}
	/* "DSP Input 2 Capture Enum" -> "DSP 2 · entrada" */
	if (cru.compare (0, 10, "DSP Input ") == 0) {
		return "DSP " + std::to_string (std::atoi (cru.c_str () + 10)) + " · entrada";
	}
	/* "Mixer Input 03 Capture Enum" -> "MIX IN 3 · sinal" */
	if (cru.compare (0, 12, "Mixer Input ") == 0) {
		return "MIX IN " + std::to_string (std::atoi (cru.c_str () + 12)) + " · sinal";
	}
	return cru;
}

std::string
scarlett_ajuda (std::string const& cru)
{
	for (const Rotulo& r : kScarlettDicas) {
		if (cru == r.cru) { return r.ajuda; }
	}
	if (cru.compare (0, 4, "PCM ") == 0 && cru.find ("Capture Enum") != std::string::npos) {
		return "O que o USB manda pro computador neste canal — é o que a gravação recebe.";
	}
	if (cru.compare (0, 16, "Analogue Output ") == 0) {
		return "O que sai na saída física do aparelho (fones/monitores).";
	}
	if (cru.compare (0, 10, "DSP Input ") == 0) {
		return "Sinal que entra no processador da placa (padrão: a Analogue equivalente).";
	}
	if (cru.compare (0, 12, "Mixer Input ") == 0) {
		return "Sinal que entra no mixer interno e pode ir para os mixes A–F.";
	}
	return "";
}

/* ordem dos comutadores: 0 = entrada/monitor, 2 = roteamento, 3 = outros, 4 = status */
int
scarlett_rank (std::string const& cru)
{
	if (cru == "Direct Monitor Playback Switch") { return 0; }
	if (cru.compare (0, 8, "Line In ") == 0) { return 0; }
	if (cru.compare (0, 16, "Analogue Output ") == 0) { return 2; }
	if (cru.compare (0, 4, "PCM ") == 0 && cru.find ("Capture Enum") != std::string::npos) { return 2; }
	if (cru.compare (0, 10, "DSP Input ") == 0) { return 2; }
	if (cru.compare (0, 12, "Mixer Input ") == 0) { return 2; }
	if (cru == "PCM Input Capture Switch") { return 2; }
	if (cru == "Sync Status") { return 4; }
	return 3;
}

/* ordem dos faders: 0 = mixes A–F, 1 = monitor direto, 2 = resto */
int
scarlett_fader_rank (std::string const& cru)
{
	if (cru.compare (0, 10, "Monitor Mix ") == 0) { return 1; }
	if (cru.compare (0, 4, "Mix ") == 0) { return 0; }
	return 2;
}

/* "Mix A Input 01 Playback Volume" -> "Mix A · 1" */
std::string
scarlett_strip (std::string const& cru)
{
	std::string s = cru;
	const std::string sufixo1 = " Playback Volume";
	const std::string sufixo2 = " Capture Volume";
	if (s.size () > sufixo1.size () && s.compare (s.size () - sufixo1.size (), sufixo1.size (), sufixo1) == 0) {
		s.erase (s.size () - sufixo1.size ());
	} else if (s.size () > sufixo2.size () && s.compare (s.size () - sufixo2.size (), sufixo2.size (), sufixo2) == 0) {
		s.erase (s.size () - sufixo2.size ());
	}
	if (s.compare (0, 12, "Monitor Mix ") == 0) { s.replace (0, 12, "Mon "); }
	size_t p;
	if ((p = s.find (" Input ")) != std::string::npos) { s.replace (p, 7, " · "); }
	if ((p = s.find (" · 0")) != std::string::npos) { s.erase (p + 4, 1); }   /* · => 2 bytes UTF-8: o 0 está em p+4 */
	return s;
}

std::string
minusculas (std::string s)
{
	for (char& c : s) { c = (char) std::tolower ((unsigned char) c); }
	return s;
}

} // namespace

/* --------------------------------------------------------------- SCARLETT */

Gtk::Widget*
MainWindow::build_scarlett_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 10, 12);
	b->pack_start (*strong ("Mixer do hardware (ALSA snd_ctl)"), false, false, 0);
	b->pack_start (*dim ("Os botões clássicos da placa (Inst/Line, AIR, 48V, Monitor Direto) ficam no "
	                     "primeiro cartão; níveis ao vivo no segundo; faders no fim. Lê o mixer pela "
	                     "interface de CONTROLE — não abre PCM, não toca som. Tudo fica bloqueado "
	                     "(READ-ONLY) até você liberar a ESCRITA."), false, false, 0);

	_card_combo = combo ();
	_card_combo->set_hexpand (true);
	_card_combo->signal_changed ().connect (sigc::mem_fun (*this, &MainWindow::on_scarlett_card_changed));
	_btn_scan = push ("PROCURAR CARTÕES", nullptr);
	_btn_scan->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_scarlett_scan));

	_write_sw = Gtk::manage (new Gtk::ToggleButton ("ESCRITA"));
	cls (*_write_sw, "spook-btn");
	cls (*_write_sw, "danger");
	_write_sw->set_tooltip_text ("Liberar ESCRITA nos faders (grava ganho real no hardware)");
	_write_sw->signal_toggled ().connect ([this] () {
		_writing = _write_sw->get_active ();
		if (_write_badge) {
			_write_badge->set_text (_writing ? "ESCRITA LIBERADA" : "READ-ONLY");
			if (_writing) { cls (*_write_badge, "danger"); }
			else { _write_badge->get_style_context ()->remove_class ("danger"); }
		}
		refresh_ctl_list ();   /* re-renderiza os faders com a nova sensibilidade */
	});

	_write_badge = label ("READ-ONLY", "spook-badge");

	Gtk::Box* top = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	top->pack_start (*_card_combo, true, true, 0);
	top->pack_start (*_btn_scan, false, false, 0);
	top->pack_start (*_write_badge, false, false, 0);
	top->pack_start (*_write_sw, false, false, 0);
	b->pack_start (*top, false, false, 0);

	_ctl_filter = entry ("filtrar controles (ex.: AIR, 48V, PCM, Mix)…");
	_ctl_filter->signal_changed ().connect (sigc::mem_fun (*this, &MainWindow::refresh_ctl_list));
	b->pack_start (*_ctl_filter, false, false, 0);

	/* BOTÕES DA PLACA — o que o usuário procura primeiro (veio da versão
	 * antiga do app ALSA Scarlett): entrada, monitoração e roteamento, com
	 * rótulos PT-BR. */
	Gtk::Box* cs = card ("BOTÕES DA PLACA");
	_switch_box = box (Gtk::ORIENTATION_VERTICAL, 2);
	Gtk::ScrolledWindow* sc_switch = scrolled (*_switch_box);
	sc_switch->set_min_content_height (280);
	cs->pack_start (*sc_switch, true, true, 0);
	b->pack_start (*cs, true, true, 0);

	/* NÍVEIS — o "Level Meter" do próprio hardware (volátil): 12 medidores
	 * ao vivo. [0] e [1] = saídas analógicas 1/2 (confirmado na bancada);
	 * os outros são internos do roteamento — ficam numerados. */
	Gtk::Box* cm = card ("NÍVEIS (ao vivo)", 6);
	Gtk::Grid* mg = Gtk::manage (new Gtk::Grid);
	mg->set_row_spacing (7);
	mg->set_column_spacing (16);
	static const char* const nomes_vu[12] = {
	    "SAÍDA 1", "SAÍDA 2", "VU 3",  "VU 4",  "VU 5",  "VU 6",
	    "VU 7",    "VU 8",    "VU 9",  "VU 10", "VU 11", "VU 12"
	};
	for (int i = 0; i < 12; ++i) {
		Gtk::Box* cell = box (Gtk::ORIENTATION_VERTICAL, 2);
		Gtk::Label* nm = label (nomes_vu[i], i < 2 ? "spook-meter-tit forte" : "spook-meter-tit");
		nm->set_xalign (0.0f);
		Gtk::LevelBar* bar = Gtk::manage (new Gtk::LevelBar);
		bar->set_min_value (0.0);
		bar->set_max_value (1.0);
		bar->set_value (0.0);
		bar->set_hexpand (true);
		cls (*bar, "spook-vu");
		bar->set_tooltip_text (std::string ("Medidor ") + std::to_string (i + 1) + "/12 do 'Level Meter' da placa. "
		    + (i == 0 ? "Saída analógica 1." : i == 1 ? "Saída analógica 2." : "Interno do roteamento."));
		cell->pack_start (*nm, false, false, 0);
		cell->pack_start (*bar, false, false, 0);
		mg->attach (*cell, i % 6, i / 6, 1, 1);
		_meter_bars.push_back (bar);
	}
	cm->pack_start (*mg, false, false, 0);
	_meter_state = dim ("abra um cartão (PROCURAR CARTÕES) para ver os níveis.");
	cm->pack_start (*_meter_state, false, false, 0);
	b->pack_start (*cm, false, false, 0);

	/* faixa de canais (faders verticais) */
	Gtk::Box* ct = card ("FAIXA DE CANAIS (mixer)", 6);
	_strip_box = box (Gtk::ORIENTATION_HORIZONTAL, 6);
	Gtk::ScrolledWindow* ss = Gtk::manage (new Gtk::ScrolledWindow);
	ss->add (*_strip_box);
	ss->set_vexpand (true);
	ss->set_policy (Gtk::POLICY_AUTOMATIC, Gtk::POLICY_AUTOMATIC);
	ss->set_size_request (-1, 210);
	ct->pack_start (*ss, true, true, 0);
	b->pack_start (*ct, false, false, 0);

	_scarlett_state = dim ("");
	b->pack_start (*_scarlett_state, false, false, 0);
	_scarlett_gain_state = dim ("");
	b->pack_start (*_scarlett_gain_state, false, false, 0);

	/* O Level Meter é volátil e merece cadência maior que o tick de 500 ms;
	 * o update checa sozinho se o mixer está aberto e a aba visível. */
	if (!_meter_tick.connected ()) {
		_meter_tick = Glib::signal_timeout ().connect (
		    sigc::mem_fun (*this, &MainWindow::update_meters), 150);
	}
	return b;
}

void
MainWindow::on_scarlett_scan ()
{
	_card_combo->remove_all ();
	std::vector<AlsaMixer::Card> cs = AlsaMixer::cards ();
	int first_scarlett = -1;
	for (size_t i = 0; i < cs.size (); ++i) {
		std::string l = std::to_string (cs[i].index) + " — " + cs[i].name
		              + " (" + cs[i].id + ")" + (cs[i].scarlett ? "  ◄ Scarlett" : "");
		_card_combo->append (l);
		if (first_scarlett < 0 && cs[i].scarlett) { first_scarlett = (int) i; }
	}
	if (cs.empty ()) {
		_scarlett_state->set_text ("nenhum cartão de som encontrado.");
		set_status ("nenhum cartão de som.", true);
		return;
	}

	/* Sem Scarlett, o cartão 0 costuma ser um HDMI (só 4 chaves IEC958, zero
	 * faders). Escolhe então o cartão com MAIS controles de mixer — é o que o
	 * usuário quer ver. */
	int escolhido = first_scarlett;
	if (escolhido < 0) {
		int melhor = -1, melhor_n = -1;
		for (size_t i = 0; i < cs.size (); ++i) {
			AlsaMixer tmp;
			std::string e;
			std::vector<CtlElem> els;
			if (tmp.open (cs[i].index, e) && tmp.read_all (els, e)) {
				if ((int) els.size () > melhor_n) { melhor_n = (int) els.size (); melhor = (int) i; }
			}
		}
		escolhido = melhor >= 0 ? melhor : 0;
	}
	_card_combo->set_active (escolhido);
	_scarlett_state->set_text (first_scarlett >= 0
	    ? "Scarlett encontrada." : "Nenhuma Scarlett conectada — mostrando o cartão com mais controles.");
	set_status ("cartões encontrados: " + std::to_string ((long) cs.size ()));
	on_scarlett_card_changed ();
}

void
MainWindow::on_scarlett_card_changed ()
{
	std::string sel = _card_combo->get_active_text ();
	if (sel.empty ()) { return; }

	int idx = std::atoi (sel.c_str ());
	std::string err;
	if (!_mixer) { _mixer.reset (new AlsaMixer); }
	if (!_mixer->open (idx, err)) { set_status (err, true); return; }

	_ctls.clear ();
	if (!_mixer->read_all (_ctls, err)) { set_status (err, true); return; }

	_scarlett_state->set_text ("cartão " + std::to_string (idx) + ": "
	                           + std::to_string ((long) _ctls.size ()) + " controles de mixer.");
	_ctl_filter->set_text ("");
	refresh_ctl_list ();
	set_status ("mixer lido (somente leitura).");
	update_engine_visuals ();
}

/* Redesenha os faders e comutadores aplicando o filtro atual. */
void
MainWindow::refresh_ctl_list ()
{
	if (!_strip_box || !_ctl_filter || !_switch_box) { return; }
	const std::string f = _ctl_filter->get_text ();
	clear (*_strip_box);
	clear (*_switch_box);
	int strips = 0, switches = 0;

	/* Ordem de exibição: comutadores primeiro (entrada/monitor → roteamento
	 * → outros → status), depois os faders (mixes A–F → monitor → resto).
	 * O filtro casa com o nome cru OU com o rótulo amigável. */
	std::vector<size_t> ordem;
	for (size_t i = 0; i < _ctls.size (); ++i) {
		const CtlElem& e = _ctls[i];
		if (!f.empty ()) {
			const std::string q = minusculas (f);
			bool casa = minusculas (e.name).find (q) != std::string::npos
			         || minusculas (scarlett_pretty (e.name)).find (q) != std::string::npos;
			if (!casa) { continue; }
		}
		const bool fader = (e.kind == "INTEGER" && e.has_range);
		if (!fader && e.kind != "ENUM" && e.kind != "BOOL") { continue; }
		ordem.push_back (i);
	}
	std::stable_sort (ordem.begin (), ordem.end (), [this] (size_t a, size_t b) {
		const CtlElem& x = _ctls[a];
		const CtlElem& y = _ctls[b];
		const bool fx = (x.kind == "INTEGER" && x.has_range);
		const bool fy = (y.kind == "INTEGER" && y.has_range);
		if (fx != fy) { return !fx; }   /* comutadores antes dos faders */
		return fx ? scarlett_fader_rank (x.name) < scarlett_fader_rank (y.name)
		          : scarlett_rank (x.name) < scarlett_rank (y.name);
	});

	int cabecalho = -1;   /* último cabeçalho de grupo já emitido */
	for (size_t k = 0; k < ordem.size (); ++k) {
		const CtlElem& e = _ctls[ordem[k]];

		if (e.kind == "INTEGER" && e.has_range) {
			/* fader vertical */
			Gtk::Box* strip = box (Gtk::ORIENTATION_VERTICAL, 4);
			cls (*strip, "spook-strip");
			cls (*strip, e.writable ? "arm" : "ro");
			strip->set_size_request (86, -1);

			Gtk::Label* nm = label (scarlett_strip (e.name), "spook-strip-name");
			nm->set_tooltip_text (e.name);
			nm->set_line_wrap (true);
			nm->set_max_width_chars (12);
			nm->set_lines (2);
			nm->set_ellipsize (Pango::ELLIPSIZE_END);
			nm->set_justify (Gtk::JUSTIFY_CENTER);
			nm->set_yalign (0.0f);

			Gtk::Label* val = label (std::to_string (e.value), "spook-strip-val");
			Gtk::Label* unit = label (e.unit.empty () ? "level" : e.unit, "spook-strip-unit");

			double lo = (double) e.min;
			double hi = (double) e.max;
			if (hi <= lo) { hi = lo + 1.0; }
			Glib::RefPtr<Gtk::Adjustment> adj =
			    Gtk::Adjustment::create ((double) e.value, lo, hi,
			                             e.step > 0 ? (double) e.step : 1.0, 10.0, 0.0);
			Gtk::Scale* sc = Gtk::manage (new Gtk::Scale (adj, Gtk::ORIENTATION_VERTICAL));
			cls (*sc, "trough-cyn");
			sc->set_draw_value (false);
			sc->set_inverted (true);          /* maior valor em cima */
			sc->set_vexpand (true);
			sc->set_size_request (-1, 120);
			sc->set_sensitive (e.writable && _writing);

			const std::string nome = e.name;
			const bool writable = e.writable;
			sc->signal_value_changed ().connect ([this, sc, val, nome, writable] () {
				long v = (long) (sc->get_value () + 0.5);
				val->set_text (std::to_string (v));
				if (!writable || !_writing) { return; }
				std::string err;
				if (!_mixer->set_integer (nome, v, err)) { set_status (err, true); }
			});

			strip->pack_start (*nm, false, false, 0);
			strip->pack_start (*sc, true, true, 0);
			strip->pack_start (*val, false, false, 0);
			strip->pack_start (*unit, false, false, 0);
			_strip_box->pack_start (*strip, false, false, 0);
			++strips;
		} else if (e.kind == "ENUM" || e.kind == "BOOL") {
			const int rk = scarlett_rank (e.name);
			if (rk != cabecalho) {
				cabecalho = rk;
				Gtk::Label* ch = label (rk == 0 ? "ENTRADAS & MONITOR"
				                   : rk == 2 ? "ROTEAMENTO (de onde vem → pra onde vai)"
				                   : rk == 4 ? "STATUS" : "OUTROS CONTROLES", "spook-ruler");
				ch->set_xalign (0.0f);
				_switch_box->pack_start (*ch, false, false, 0);
			}
			Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 10);
			cls (*row, "spook-row");
			Gtk::Label* nm = label (scarlett_pretty (e.name), "spook-strong");
			nm->set_ellipsize (Pango::ELLIPSIZE_END);
			std::string dica = scarlett_ajuda (e.name);
			nm->set_tooltip_text (dica.empty () ? e.name : e.name + "\n" + dica);
			row->pack_start (*nm, true, true, 0);
			Gtk::Label* ty = label (e.kind, "spook-badge");
			row->pack_start (*ty, false, false, 0);

			if (e.kind == "ENUM" && !e.items.empty ()) {
				Gtk::ComboBoxText* cb = combo ();
				for (size_t k = 0; k < e.items.size (); ++k) { cb->append (e.items[k]); }
				cb->set_active_text (e.value_text);
				cb->set_sensitive (e.writable && _writing);
				const std::string nome = e.name;
				const bool writable = e.writable;
				cb->signal_changed ().connect ([this, cb, nome, writable] () {
					if (!writable || !_writing) { return; }
					std::string err;
					if (!_mixer->set_enum (nome, cb->get_active_text (), err)) { set_status (err, true); }
				});
				cb->set_size_request (150, -1);
				row->pack_start (*cb, false, false, 0);
			} else {
				row->pack_start (*label (std::to_string (e.value), "spook-strip-val"), false, false, 0);
			}
			_switch_box->pack_start (*row, false, false, 0);
			++switches;
		}
	}

	if (strips == 0) {
		_strip_box->pack_start (*label ("(nenhum fader — clique em PROCURAR CARTÕES)", "spook-empty"),
		                        false, false, 0);
	}
	if (switches == 0) {
		_switch_box->pack_start (*label ("(nada)", "spook-empty"), false, false, 0);
	}
	_strip_box->show_all ();
	_switch_box->show_all ();
}

/* Medidores ao vivo ("Level Meter" do hardware): 12 valores 0..4095.
 * Só lê com o mixer aberto e a aba SCARLETT à vista (nada de trabalho oculto). */
bool
MainWindow::update_meters ()
{
	if (_meter_bars.empty () || !_mixer || !_mixer->is_open ()) { return true; }
	if (_nb && _nb->get_current_page () != kTabScarlett) { return true; }

	std::vector<long> v;
	std::string err;
	if (!_mixer->read_meters (v, err)) {
		if (_meter_state) { _meter_state->set_text (err); }
		return true;
	}

	for (size_t i = 0; i < _meter_bars.size () && i < v.size (); ++i) {
		long x = v[i];
		if (x < 0) { x = 0; }
		if (x > 4095) { x = 4095; }
		_meter_bars[i]->set_value ((double) x / 4095.0);
	}
	if (_meter_state) {
		_meter_state->set_text (std::to_string ((long) v.size ())
		    + " medidores lidos do hardware ('Level Meter').");
	}
	return true;
}

/* ----------------------------------------------------------------- PLUGINS */

static const char*
plugin_badge_class (std::string const& type)
{
	if (type == "LV2")    { return "lv2"; }
	if (type == "LADSPA") { return "ladspa"; }
	if (type == "VST2" || type == "VST3" || type == "VST") { return "vst"; }
	if (type == "Lua")    { return "lua"; }
	return "other";
}

Gtk::Widget*
MainWindow::build_plugins_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 10, 12);
	b->pack_start (*strong ("Plugins (PluginManager do SPECTER)"), false, false, 0);
	b->pack_start (*dim ("\"Só cache\" é instantâneo. A varredura completa leva dezenas de segundos "
	                     "e é o mesmo scan que o SPECTER faz ao abrir."), false, false, 0);

	Gtk::Box* btns = box (Gtk::ORIENTATION_HORIZONTAL, 8);
	_btn_pcache = push ("LISTAR (SÓ CACHE)", "cyan");
	_btn_pcache->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_plugins_cache));
	_btn_pfull = push ("VARREDURA COMPLETA", nullptr);
	_btn_pfull->signal_clicked ().connect (sigc::mem_fun (*this, &MainWindow::on_plugins_full));
	btns->pack_start (*_btn_pcache, false, false, 0);
	btns->pack_start (*_btn_pfull, false, false, 0);
	b->pack_start (*btns, false, false, 0);

	_plug_state = dim ("nada listado.");
	b->pack_start (*_plug_state, false, false, 0);

	Gtk::Box* c = card ("CATÁLOGO");
	_plugins = box (Gtk::ORIENTATION_VERTICAL, 0);
	c->pack_start (*scrolled (*_plugins), true, true, 0);
	b->pack_start (*c, true, true, 0);
	return b;
}

void
MainWindow::on_plugins_cache ()
{
	plugins_from_cache ();
	on_plugins_scanned ();
}

void
MainWindow::on_plugins_full ()
{
	if (_plugins_busy) { set_status ("varredura já em andamento…"); return; }
	if (_scan_thread.joinable ()) { _scan_thread.join (); }

	_plugins_busy = true;
	_btn_pcache->set_sensitive (false);
	_btn_pfull->set_sensitive (false);
	on_plugins_cache ();
	set_status ("varrendo plugins — isso leva dezenas de segundos, pode continuar usando a janela…");
	log_line ("[PLUGINS] varredura completa iniciada em segundo plano");

	_scan_thread = std::thread ([this] () {
		plugins_full_scan ();
		_plugins_done.emit ();
	});
}

void
MainWindow::on_plugins_scanned ()
{
	_plugins_busy = false;
	if (_btn_pcache) { _btn_pcache->set_sensitive (true); }
	if (_btn_pfull)  { _btn_pfull->set_sensitive (true); }

	clear (*_plugins);
	std::vector<PluginEntry> l = plugin_list ();
	for (size_t i = 0; i < l.size (); ++i) {
		Gtk::Box* row = box (Gtk::ORIENTATION_HORIZONTAL, 10);
		cls (*row, "spook-row");
		char idx[8];
		std::snprintf (idx, sizeof (idx), "%03zu", i + 1);
		Gtk::Label* n = label (idx, "spook-row-idx");
		n->set_size_request (28, -1);
		row->pack_start (*n, false, false, 0);
		Gtk::Label* ty = label (l[i].type, "spook-badge");
		cls (*ty, plugin_badge_class (l[i].type));
		row->pack_start (*ty, false, false, 0);
		Gtk::Label* nm = strong (l[i].name);
		nm->set_ellipsize (Pango::ELLIPSIZE_END);
		row->pack_start (*nm, true, true, 0);
		row->pack_start (*label (l[i].io, "spook-strip-unit"), false, false, 0);
		row->pack_start (*label (l[i].creator, "spook-dim"), false, false, 0);
		_plugins->pack_start (*row, false, false, 0);
	}
	if (l.empty ()) {
		_plugins->pack_start (*label ("(nenhum plugin — use LISTAR SÓ CACHE ou a varredura)",
		                              "spook-empty"), false, false, 0);
	}
	_plugins->show_all ();
	_plug_state->set_text (std::to_string ((long) l.size ()) + " plugins.");
	set_status ("plugins listados: " + std::to_string ((long) l.size ()));
}

/* --------------------------------------------------------------------- LOG */

Gtk::Widget*
MainWindow::build_log_tab ()
{
	Gtk::Box* b = box (Gtk::ORIENTATION_VERTICAL, 8, 10);
	b->pack_start (*dim ("Avisos/erros do PBD (o motor fala por Receiver/Transmitter) e a nossa "
	                     "trilha de eventos."), false, false, 0);

	_log_buf = Gtk::TextBuffer::create ();
	_log_buf->set_text (
	    "SPECTER — FASE 4 (binário único)\n"
	    "motor: libardour (dinâmico, SEM GUI externa)   ·   UI: gtkmm-3.0\n"
	    "backend padrão: None (Dummy) — sobe o motor processando silêncio, sem som\n"
	    "tema: escuro de estúdio   ·   abas: ARRANJO · MIXER · VOZ · FX · MASTER · PROJETO · AÇÕES · ENGINE · SCARLETT · PLUGINS · LOG\n"
	    "\n"
	    "aguardando comandos…\n");
	_log_view = Gtk::manage (new Gtk::TextView (_log_buf));
	_log_view->set_editable (false);
	_log_view->set_monospace (true);
	cls (*_log_view, "spook-console");
	_log_scroll = scrolled (*_log_view);
	Gtk::Box* c = card ("CONSOLE");
	c->pack_start (*_log_scroll, true, true, 0);
	b->pack_start (*c, true, true, 0);
	return b;
}

void
MainWindow::drain_log ()
{
	std::vector<std::string> lines = log_drain ();
	if (lines.empty ()) { return; }
	for (size_t i = 0; i < lines.size (); ++i) {
		Gtk::TextBuffer::iterator it = _log_buf->end ();
		_log_buf->insert (it, lines[i] + "\n");
	}
	if (_log_scroll) {
		Glib::RefPtr<Gtk::Adjustment> adj = _log_scroll->get_vadjustment ();
		adj->set_value (adj->get_upper () - adj->get_page_size ());
	}
}

/* --------------------------------------------------------------- RODAPÉ */

Gtk::Widget*
MainWindow::build_statusbar ()
{
	Gtk::Box* s = box (Gtk::ORIENTATION_HORIZONTAL, 10);
	cls (*s, "spook-statusbar");
	_status = label ("pronto.", "spook-status");
	s->pack_start (*_status, true, true, 0);
	_status_version = label ("SPECTER v0.1 · FASE 4 · motor próprio + ALSA", "spook-ver");
	s->pack_start (*_status_version, false, false, 0);
	return s;
}

/* -------------------------------------------------------------------- tick */

bool
MainWindow::on_tick ()
{
	if (_tick_busy) { return true; }
	_tick_busy = true;

	drain_log ();

	if (_engine->engine_running ()) {
		std::string s = "no ar: " + _engine->backend_name ()
		              + "  @ " + std::to_string ((long) _engine->sample_rate ()) + " Hz";
		if (_engine->session_open ()) { s += "   ·   sessão \"" + _engine->session_name () + "\""; }
		_engine_state->set_text (s);
	} else {
		_engine_state->set_text ("parado.");
	}

	/* medidores reais (CPU / memória do Arch) */
	double pct = cpu_load (_cpu_prev_total, _cpu_prev_idle);
	char buf[32];
	std::snprintf (buf, sizeof (buf), "%3.0f%%", pct);
	if (_cpu_bar) { _cpu_bar->set_value (pct); }
	if (_cpu_label) { _cpu_label->set_text (buf); }
	if (_eng_cpu_bar) { _eng_cpu_bar->set_value (pct); }
	if (_eng_cpu_val) { _eng_cpu_val->set_text (buf); }

	std::string mtxt;
	double mp = mem_load (mtxt);
	if (_eng_mem_bar) { _eng_mem_bar->set_value (mp); }
	if (_eng_mem_val) { _eng_mem_val->set_text (mtxt); }

	/* DAW: LCD do transporte e medidores do mixer/master (só na aba visível) */
	if (_daw->attached ()) {
		refresh_transport ();
		const int pg = _nb ? _nb->get_current_page () : -1;
		if (pg == kTabMixer)  { refresh_mixer (); }
		if (pg == kTabArrange) { refresh_arrange (); }
		if (pg == kTabMaster) { refresh_master (); }
	}

	/* Autosave: salva o estado quando a sessão está sujeita a dirty e o
	 * intervalo configurado já passou. Roda no tick da UI (thread única),
	 * evitando o save_state de outra thread (que travava o motor). */
	{
		const unsigned iv = _engine->autosave_interval ();
		if (iv > 0 && _daw->attached ()) {
			const long long agora = g_get_monotonic_time ();
			if (agora - _last_autosave_us >= (long long) iv * 1000000LL) {
				if (_daw->session_dirty ()) {
					_engine->autosave_now ();
				}
				_last_autosave_us = agora;
			}
		}
	}

	update_engine_visuals ();

	_tick_busy = false;
	return true;
}

/* ------------------------------------------------ diagnóstico headless (env) */

void
MainWindow::show_tab (int n)
{
	if (!_nb) { return; }
	if (n < 0 || n >= (int) _nb->get_n_pages ()) { return; }
	_nb->set_current_page (n);
}

void
MainWindow::debug_bootstrap_session ()
{
	if (!_sess_dir || !_sess_name) { return; }
	int ignored = system ("rm -rf /tmp/opencode/spook-ui-dump");
	(void) ignored;
	_sess_dir->set_text ("/tmp/opencode/spook-ui-dump");
	_sess_name->set_text ("uidump");
	if (!_engine->engine_running ()) { on_start (); }
	on_session_open ();
	if (_track_name) { _track_name->set_text ("Bateria"); }
	on_track_new ();
	if (_track_name) { _track_name->set_text ("Teclado"); }
	on_track_new_midi ();
	std::string section_err;
	_daw->add_arranger_section ("Intro", 8, section_err);
	_daw->locate ((long long) (_engine->session_sample_rate () * (60.0 / 120.0) * 4.0 * 8.0));
	_daw->add_arranger_section ("Verso", 8, section_err);
	_daw->locate (0);
	const std::vector<RouteStrip> demo_strips = _daw->strips ();
	for (size_t i = 0; i < demo_strips.size (); ++i) {
		if (demo_strips[i].is_midi && !demo_strips[i].is_master) {
			_daw->add_midi_clip ((int) i, "Beat 01", 4, section_err);
			break;
		}
	}
	on_marker_add ();
	refresh_transport ();
	refresh_mixer ();
	refresh_arrange ();
	refresh_markers ();
}

/* Teste E2E de GRAVAÇÃO headless (SPOOK_TEST_RECORD=<segundos>): percorre o
 * MESMO caminho da GUI — motor no ar, sessão aberta, trilha criada (com
 * auto-conexão de entrada), ARM, REC e ROLAR; um timer para e salva no fim.
 * Os WAVs caem em <sessão>/interchange/<sessão>/audiofiles/. Só diagnóstico.
 * Backend/dispositivo podem vir por SPOOK_ENGINE_BACKEND / SPOOK_ENGINE_DEVICE
 * (o mesmo que a aba ENGINE mostra). */
void
MainWindow::debug_record_test (double segundos)
{
	if (!_sess_dir || !_sess_name || !_backend_combo || !_device_entry) { return; }
	_sess_dir->set_text ("/tmp/opencode/spook-rec-test");
	_sess_name->set_text ("rectest");

	if (const char* be = std::getenv ("SPOOK_ENGINE_BACKEND")) {
		const std::string alvo = minusculas (be);
		Glib::RefPtr<Gtk::TreeModel> m = _backend_combo->get_model ();
		int idx = 0, achou = -1;
		if (m) {
			Gtk::TreeModel::Children kids = m->children ();
			for (Gtk::TreeModel::iterator it = kids.begin (); it != kids.end (); ++it, ++idx) {
				Glib::ustring txt;
				it->get_value (0, txt);
				if (minusculas (txt.raw ()).find (alvo) != std::string::npos) { achou = idx; break; }
			}
		}
		if (achou >= 0) { _backend_combo->set_active (achou); }
		else { std::fprintf (stderr, "[REC-TEST] backend '%s' nao encontrado\n", be); }
	}
	if (const char* dv = std::getenv ("SPOOK_ENGINE_DEVICE")) {
		_device_entry->set_text (dv);
	}

	std::fprintf (stderr, "[REC-TEST] backend=\"%s\" dispositivo=\"%s\" %.1f s\n",
	              _backend_combo->get_active_text ().c_str (),
	              _device_entry->get_text ().c_str (), segundos);

	if (!_engine->engine_running ()) { on_start (); }
	if (!_engine->engine_running ()) {
		std::fprintf (stderr, "[REC-TEST] motor NAO subiu (ver status na janela)\n");
		return;
	}
	on_session_open ();
	if (!_engine->session_open ()) {
		std::fprintf (stderr, "[REC-TEST] sessao NAO abriu\n");
		return;
	}
	if (_track_name) { _track_name->set_text ("Gravacao"); }
	on_track_new ();
	if (!_daw->attached ()) {
		std::fprintf (stderr, "[REC-TEST] DAW nao anexou\n");
		return;
	}

	_daw->arm_all (true);
	_daw->set_record_enabled (true);
	_daw->toggle_roll ();
	std::fprintf (stderr, "[REC-TEST] gravando...\n");
	refresh_transport ();
	refresh_mixer ();

	Glib::signal_timeout ().connect ([this] () {
		_daw->stop ();
		_daw->set_record_enabled (false);
		_daw->arm_all (false);
		std::string err;
		if (_daw->save (err)) { std::fprintf (stderr, "[REC-TEST] parado e salvo\n"); }
		else { std::fprintf (stderr, "[REC-TEST] parado; save falhou: %s\n", err.c_str ()); }
		std::fprintf (stderr, "[REC-TEST] sessao em /tmp/opencode/spook-rec-test/rectest\n");
		refresh_transport ();
		refresh_mixer ();
		return false;
	}, (guint) (segundos * 1000.0));
}

/* Teste funcional dos atalhos: monta GdkEventKey sintéticos e chama o MESMO
 * handler ligado a signal_key_press_event. Exercita a lógica de atalho (espaço,
 * R, L, M, Del, Home/End, Ctrl+Z/Y/S) sem depender de foco do X. Ligado por
 * SPOOK_KEYTEST=1. */
void
MainWindow::debug_key_test ()
{
	struct Caso { guint key; guint state; const char* nome; };
	const Caso casos[] = {
		{ GDK_KEY_space,    0,                "espaço  (play)" },
		{ GDK_KEY_space,    0,                "espaço  (pausar)" },
		{ GDK_KEY_r,        0,                "R  (arm rec)" },
		{ GDK_KEY_r,        0,                "R  (desarmar)" },
		{ GDK_KEY_l,        0,                "L  (loop)" },
		{ GDK_KEY_l,        0,                "L  (loop off)" },
		{ GDK_KEY_m,        0,                "M  (marcador)" },
		{ GDK_KEY_Delete,   0,                "Del (remove clip selecionado ou marcador no cursor)" },
		{ GDK_KEY_End,      0,                "End (fim)" },
		{ GDK_KEY_Home,     0,                "Home (início)" },
		{ GDK_KEY_z,        GDK_CONTROL_MASK, "Ctrl+Z (desfazer)" },
		{ GDK_KEY_z,        GDK_CONTROL_MASK, "Ctrl+Z (desfazer 2)" },
		{ GDK_KEY_y,        GDK_CONTROL_MASK, "Ctrl+Y (refazer)" },
		{ GDK_KEY_s,        GDK_CONTROL_MASK, "Ctrl+S (salvar)" },
	};

	for (size_t i = 0; i < sizeof (casos) / sizeof (casos[0]); ++i) {
		GdkEventKey ev;
		std::memset (&ev, 0, sizeof (ev));
		ev.type   = GDK_KEY_PRESS;
		ev.keyval = casos[i].key;
		ev.state  = casos[i].state;

		const bool pego = on_key_press (&ev);

		std::string l = std::string ("[TECLA] ") + casos[i].nome
		              + " -> " + (pego ? "tratada" : "IGNORADA")
		              + " | rolling=" + (_daw->rolling () ? "sim" : "nao")
		              + " arm="     + (_daw->record_enabled () ? "sim" : "nao")
		              + " loop="    + (_daw->loop_active () ? "sim" : "nao")
		              + " locais="  + std::to_string ((long) _daw->markers ().size ())
		              + " amostras=" + _daw->pos_samples ();
		log_line (l);
	}

	/* com o foco num Entry, o atalho NÃO deve roubar a tecla */
	if (_track_name) {
		_track_name->grab_focus ();
		GdkEventKey ev;
		std::memset (&ev, 0, sizeof (ev));
		ev.type = GDK_KEY_PRESS;
		ev.keyval = GDK_KEY_space;
		const bool pego = on_key_press (&ev);
		log_line (std::string ("[TECLA] espaço com foco num Entry -> ")
		          + (pego ? "TRATADA (ERRADO: roubou a tecla)" : "ignorada (correto)"));
	}
}

bool
MainWindow::add_plugin (int idx, std::string const& uid, std::string& err)
{
	if (!_daw->attached ()) { err = "nenhuma sessao aberta"; return false; }
	return _daw->add_plugin (idx, uid, err);
}

} // namespace spook
