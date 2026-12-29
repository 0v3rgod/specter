/* SPECTER: servidor remoto SPOOK (item 21) — off por padrão.
 *
 * Só sobe se SPOOK_REMOTE=1. Escuta em loopback (127.0.0.1) — rede privada.
 * Autenticação por token: env SPOOK_REMOTE_TOKEN (se vazio, usa token fixo
 * "spook-local-dev" apenas para loopback). Comandos: PING, STATUS.
 * Nada é transmitido além da loopback e não há interface de usuário. */
#pragma once
#include <string>

namespace spook {

/* Inicia o servidor remoto (loopback). Retorna false se já foi iniciado. */
bool start_remote_server ();

/* Para o servidor (fecha sockets). */
void stop_remote_server ();

} // namespace spook