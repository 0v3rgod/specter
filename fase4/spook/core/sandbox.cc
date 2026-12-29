/* SPECTER: sandbox de plugins (item 22) — allowlist de URIs. */
#include "core/sandbox.h"

#include <vector>

namespace spook {

namespace {
std::vector<std::string>& allowlist ()
{
	static std::vector<std::string> v;
	return v;
}

void init_allowlist ()
{
	if (!allowlist().empty()) { return; }
	allowlist().push_back ("urn:ardour:a-eq");
	allowlist().push_back ("urn:ardour:a-comp");
	allowlist().push_back ("urn:ardour:a-delay");
	allowlist().push_back ("urn:ardour:a-reverb");
	allowlist().push_back ("urn:ardour:a-exp");
	allowlist().push_back ("http://kxstudio.sf.net/carla/plugins/carlapatchbaycv");
	allowlist().push_back ("http://lxplus.sourceforge.net/plugin/a-comp");
}

} // namespace

bool
is_plugin_allowed (std::string const& uri)
{
	init_allowlist ();
	for (auto const& u : allowlist ()) {
		if (u == uri) { return true; }
	}
	return false;
}

} // namespace spook
