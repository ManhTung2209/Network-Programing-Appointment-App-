#ifndef COMMAND_ROUTER_H
#define COMMAND_ROUTER_H

#include "server_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Route command to appropriate handler
 * @param pc Parsed command struct
 * @param response Output buffer for response
 * @param session Client session
 */
void route_command(ParsedCommand *pc, char *response, ClientSession *session);
 
#ifdef __cplusplus
}
#endif

#endif // COMMAND_ROUTER_H
