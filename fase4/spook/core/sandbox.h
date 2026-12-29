/* SPECTER: sandbox de plugins (item 22) — allowlist de URIs. */
#pragma once
#include <string>

namespace spook {

/* Verifica se o URI de um plugin está na allowlist (LV2 vendorizados). */
bool is_plugin_allowed (std::string const& uri);

} // namespace spook
