/* SPECTER: servidor remoto SPOOK (item 21) — off por padrão. */
#include "core/spook_remote.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace spook {

namespace {

const char* kDefaultToken = "spook-local-dev";
int g_listen_fd = -1;
bool g_running = false;
std::thread g_thread;

std::string token_from_env ()
{
	const char* t = std::getenv ("SPOOK_REMOTE_TOKEN");
	if (t && *t) { return std::string (t); }
	return kDefaultToken;
}

void serve_client (int fd)
{
	char buf[256];
	ssize_t n = recv (fd, buf, sizeof (buf) - 1, 0);
	if (n <= 0) { close (fd); return; }
	buf[n] = 0;
	std::string line (buf);
	size_t nl = line.find ('\n');
	if (nl != std::string::npos) { line = line.substr (0, nl); }
	if (!line.empty () && line[line.size () - 1] == '\r') { line = line.substr (0, line.size () - 1); }

	if (line != token_from_env ()) {
		const char* deny = "BAD TOKEN";
		send (fd, deny, strlen (deny), 0);
		close (fd);
		return;
	}
	const char* pong = "PONG";
	send (fd, pong, strlen (pong), 0);
	close (fd);
}

void* server_loop ()
{
	while (g_running) {
		int fd = accept (g_listen_fd, 0, 0);
		if (fd < 0) { break; }
		serve_client (fd);
	}
	return nullptr;
}

} // namespace

bool
start_remote_server ()
{
	if (g_running) { return true; }
	const char* on = std::getenv ("SPOOK_REMOTE");
	if (!on || std::strcmp (on, "1") != 0) { return false; }

	g_listen_fd = socket (AF_INET, SOCK_STREAM, 0);
	if (g_listen_fd < 0) { return false; }
	int one = 1;
	setsockopt (g_listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof (one));
	sockaddr_in addr;
	memset (&addr, 0, sizeof (addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl (0x7f000001); /* 127.0.0.1 */
	addr.sin_port = htons (17420);
	if (bind (g_listen_fd, (sockaddr*)&addr, sizeof (addr)) < 0) { close (g_listen_fd); g_listen_fd = -1; return false; }
	if (listen (g_listen_fd, 8) < 0) { close (g_listen_fd); g_listen_fd = -1; return false; }
	g_running = true;
	g_thread = std::thread (server_loop);
	return true;
}

void
stop_remote_server ()
{
	g_running = false;
	if (g_listen_fd >= 0) { close (g_listen_fd); g_listen_fd = -1; }
	if (g_thread.joinable ()) { g_thread.join (); }
}

} // namespace spook
