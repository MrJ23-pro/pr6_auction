#include "../include/retry.h"
#include "message.h"
#include "../include/log.h" // Ajout nécessaire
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
    static time_t last_debug = 0;
    
    // Afficher un message de débogage toutes les 5 secondes
    if (mode_verbeux && now - last_debug >= 5) {
        verbose_printf("[DEBUG] retry_tick appelé à %ld\n", now);
        
        // Afficher les requêtes actives
        int active_count = 0;
        for (int j = 0; j < MAX_PENDING_REQ; ++j) {
            if (pending[j].active) {
                active_count++;
                verbose_printf("[DEBUG] Requête active: code=%d, retry_count=%d, last_sent=%ld\n", 
                              pending[j].code, pending[j].retry_count, pending[j].last_sent);
            }
        }
        if (active_count == 0) {
            verbose_printf("[DEBUG] Aucune requête active\n");
        }
        
        last_debug = now;
    }
    
    for (int i = 0; i < MAX_PENDING_REQ; ++i) {
        if (!pending[i].active) continue;
        if (now - pending[i].last_sent >= RETRY_TIMEOUT && pending[i].retry_count < MAX_RETRY) {
            if (pending[i].code == REQ_CODE4) {
                // Relance CODE 4
                handle_code4_response(udp_sock, &pending[i].addr, pending[i].local_id, pending[i].local_port);
                verbose_printf("[RETRY] Relance CODE 4 vers pair (tentative %d)\n", pending[i].retry_count + 1);
            } else if (pending[i].code == REQ_CODE7) {
                // Relance CODE 7 via UDP (à implémenter si besoin)
                verbose_printf("[RETRY] Relance CODE 7 UDP non implémentée\n");
            } else if (pending[i].code == REQ_CODE11 || pending[i].code == REQ_CODE12) {
                // Pour CODE 11 et CODE 12, on ne relance pas (cas particulier)
                // On marque simplement comme traité après le délai
                verbose_printf("[INFO] Pas de relance pour CODE %d (attente enchère)\n", pending[i].code);
                pending[i].active = 0;
                continue;
            }
            pending[i].last_sent = now;
            pending[i].retry_count++;
        } else if (pending[i].retry_count >= MAX_RETRY) {
            verbose_printf("[RETRY] Abandon requête code %d après %d tentatives\n", pending[i].code, pending[i].retry_count);
            pending[i].active = 0;
        }
    }
}
