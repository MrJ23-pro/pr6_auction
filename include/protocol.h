#ifndef PROTOCOL_H
#define PROTOCOL_H

#include "peer.h"
#include <stdint.h>
#include <netinet/in.h>
#include <sys/types.h>

void handle_peer_protocol(int udp_sock, PeerList *peerlist, unsigned char *buf, ssize_t n, struct sockaddr_in6 *src);

#endif // PROTOCOL_H
