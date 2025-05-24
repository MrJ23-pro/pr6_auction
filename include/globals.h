#ifndef GLOBALS_H
#define GLOBALS_H

#include <stdint.h>
#include <stdio.h>
#include "peer.h"

// Variables globales partagées entre les fichiers
extern int mode_verbeux;
extern uint16_t mon_id;
extern uint16_t mon_tcp_port;
extern PeerList peerlist;
extern FILE *log_fp;
extern FILE *err_fp;

#endif // GLOBALS_H
