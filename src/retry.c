#include "../include/retry.h"
#include "message.h"
#include <string.h>
#include <stdio.h>

static PendingRequest pending[MAX_PENDING_REQ];

void retry_init() {
    memset(pending, 0, sizeof(pending));
}

// Ajoute une requête à surveiller
int retry_add(int code, struct sockaddr_in6 *addr, uint32_t local_id, uint16_t local_port) {
    for (int i = 0; i < MAX_PENDING_REQ; ++i) {
        if (!pending[i].active) {
            pending[i].active = 1;
            pending[i].code = code;
            pending[i].addr = *addr;
            pending[i].last_sent = time(NULL);
            pending[i].retry_count = 0;
            pending[i].local_id = local_id;
            pending[i].local_port = local_port;
            return 0;
        }
    }
    return -1; // Plus de place
}

// Marque toutes les requêtes d'un code comme acquittées (désarme toutes les relances CODE 4 par exemple)
void retry_ack(int code, struct sockaddr_in6 *addr) {
    (void)addr; // On ignore l'adresse, on désarme tout du code
    for (int i = 0; i < MAX_PENDING_REQ; ++i) {
        if (pending[i].active && pending[i].code == code) {
            pending[i].active = 0;
        }
    }
}

// À appeler périodiquement pour relancer si besoin
void retry_tick(int udp_sock) {
    time_t now = time(NULL);
    for (int i = 0; i < MAX_PENDING_REQ; ++i) {
        if (!pending[i].active) continue;
        if (now - pending[i].last_sent >= RETRY_TIMEOUT && pending[i].retry_count < MAX_RETRY) {
            if (pending[i].code == REQ_CODE4) {
                // Relance CODE 4
                handle_code4_response(udp_sock, &pending[i].addr, pending[i].local_id, pending[i].local_port);
                printf("[RETRY] Relance CODE 4 vers pair (tentative %d)\n", pending[i].retry_count+1);
            } else if (pending[i].code == REQ_CODE7) {
                // Relance CODE 7 via UDP (à implémenter si besoin)
                // TODO: ajouter fonction d'envoi UDP CODE 7 si nécessaire
                printf("[RETRY] Relance CODE 7 UDP non implémentée\n");
            }
            pending[i].last_sent = now;
            pending[i].retry_count++;
        } else if (pending[i].retry_count >= MAX_RETRY) {
            printf("[RETRY] Abandon requête code %d après %d tentatives\n", pending[i].code, pending[i].retry_count);
            pending[i].active = 0;
        }
    }
}
