#include "../include/message.h"
#include "../include/peer.h"
#include "../include/log.h"
#include "../include/crypto.h"
#include "../include/auction.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <time.h>
#include <ctype.h>

// Accès à l'identifiant local du pair
extern uint32_t mon_id;

// --- Heartbeat superviseur ---

// Envoie un heartbeat à tous les pairs pour chaque vente dont on est superviseur
int send_code32_heartbeat(int udp_sock, Auction *ventes_actives, int nb_ventes_actives, PeerList *peerlist) {
    if (mode_verbeux) {
        printf("[DEBUG] Appel send_code32_heartbeat : nb_ventes_actives=%d\n", nb_ventes_actives);
    }

    int count = 0;
    for (int i = 0; i < nb_ventes_actives; i++) {
        if (ventes_actives[i].active && ventes_actives[i].id_superviseur == mon_id) {
            MsgCode32 hb;
            hb.code = MSGCODE_HEARTBEAT;
            hb.id_superviseur = mon_id;
            hb.numv = ventes_actives[i].numero_vente;

            for (int j = 0; j < peerlist->count; j++) {
                if (!peerlist->peers[j].actif || peerlist->peers[j].id == mon_id) continue;

                struct sockaddr_in6 *addr = &peerlist->peers[j].addr;
                sendto(udp_sock, &hb, sizeof(hb), 0, (struct sockaddr *)addr, sizeof(*addr));
                count++;

                if (mode_verbeux) {
                    printf("[HEARTBEAT] Envoi heartbeat NUMV=%u à pair ID=%u\n",
                           hb.numv, peerlist->peers[j].id);
                }
            }
        }
    }
    return count;
}


// Handler pour la réception d'un heartbeat superviseur
void handle_code32_heartbeat(const unsigned char *buf, size_t len, PeerList *peerlist) {
    if (mode_verbeux) {
        printf("[DEBUG HB] handle_code32_heartbeat called\n");
    }
    if (len < sizeof(MsgCode32)) {
        if (mode_verbeux) printf("[DEBUG HB] Received heartbeat too short (len=%zu)\n", len);
        return;
    }
    const MsgCode32 *hb = (const MsgCode32 *)buf;
    if (mode_verbeux) {
        printf("[DEBUG HB] Received HB: SUPER_ID=%u, NUMV=%u\n", hb->id_superviseur, hb->numv);
    }

    bool found = false;
    for (int i = 0; i < nb_ventes_actives; i++) {
        if (ventes_actives[i].numero_vente == hb->numv &&
            ventes_actives[i].id_superviseur == hb->id_superviseur &&
            ventes_actives[i].active) {
            ventes_actives[i].dernier_heartbeat_superviseur = time(NULL);
            if (mode_verbeux) {
                printf("[DEBUG HB] Updated heartbeat for SUPER_ID=%u, NUMV=%u at time %ld\n", hb->id_superviseur, hb->numv, (long)ventes_actives[i].dernier_heartbeat_superviseur);
            }
            found = true;

            if (mode_verbeux) {
                verbose_printf("[HEARTBEAT] Reçu pour vente NUMV=%u du superviseur ID=%u\n",
                               hb->numv, hb->id_superviseur);
            }
            break;
        }
    }

    if (!found && mode_verbeux) {
        verbose_printf("[HEARTBEAT] ⚠️ Vente NUMV=%u superviseur ID=%u non trouvée (ou inactive)\n",
                       hb->numv, hb->id_superviseur);
    }
}


// Variables globales pour gérer les demandes d'annulation
CancellationRequest cancellation_requests[MAX_CANCELLATION_REQUESTS];
int nb_cancellation_requests = 0;

// Variable externe déclarée dans main.c
extern uint32_t mon_id;
extern Auction ventes_actives[];
extern int nb_ventes_actives;

// Fonction pour vérifier si un superviseur est toujours actif
bool check_supervisor_active(uint16_t supervisor_id, PeerList *peerlist) {
    Peer *supervisor = peerlist_find_by_id(peerlist, supervisor_id);
    if (supervisor == NULL || !supervisor->actif) {
        return false;
    }
    return true;
}

// Fonction pour ajouter une demande d'annulation
int add_cancellation_request(uint32_t numv, uint32_t id_disparu, uint32_t id_demandeur) {
    // Vérifier si cette demande existe déjà
    for (int i = 0; i < nb_cancellation_requests; i++) {
        if (cancellation_requests[i].numv == numv && 
            cancellation_requests[i].id_disparu == id_disparu && 
            cancellation_requests[i].active) {
            // La demande existe déjà
            return -1;
        }
    }
    
    // Ajouter la nouvelle demande
    if (nb_cancellation_requests < MAX_CANCELLATION_REQUESTS) {
        cancellation_requests[nb_cancellation_requests].numv = numv;
        cancellation_requests[nb_cancellation_requests].id_disparu = id_disparu;
        cancellation_requests[nb_cancellation_requests].id_demandeur = id_demandeur;
        cancellation_requests[nb_cancellation_requests].timestamp = time(NULL);
        cancellation_requests[nb_cancellation_requests].active = true;
        nb_cancellation_requests++;
        return 0;
    }
    
    return -1; // Liste pleine
}

// Fonction pour désactiver une demande d'annulation
void deactivate_cancellation_request(uint32_t numv, uint32_t id_demandeur) {
    for (int i = 0; i < nb_cancellation_requests; i++) {
        if (cancellation_requests[i].numv == numv && 
            cancellation_requests[i].id_demandeur == id_demandeur && 
            cancellation_requests[i].active) {
            cancellation_requests[i].active = false;
            break;
        }
    }
}

// Fonction pour envoyer un message CODE 30 (annulation de transaction)
int send_code30(int sockfd, uint32_t id_emetteur, uint32_t id_disparu, uint32_t numv) {
    MsgCode30 msg;
    struct sockaddr_in6 mcast_addr = {0};
    
    // Préparer l'adresse multicast
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &mcast_addr.sin6_addr);
    
    // Préparer le message
    msg.code = 30;
    msg.id_emetteur = htonl(id_emetteur);
    msg.id_disparu = htonl(id_disparu);
    msg.numv = htonl(numv);
    
    // Signer le message
    unsigned char to_sign[13]; // code + id_emetteur + id_disparu + numv
    to_sign[0] = 30;
    memcpy(to_sign + 1, &msg.id_emetteur, 4);
    memcpy(to_sign + 5, &msg.id_disparu, 4);
    memcpy(to_sign + 9, &msg.numv, 4);
    
    unsigned char signature[SIG_SIZE];
    size_t sig_len = 0;
    sign_message(to_sign, 13, signature, &sig_len);
    
    msg.lsig = htons((uint16_t)sig_len);
    memcpy(msg.sig, signature, sig_len);
    
    // Envoyer le message
    ssize_t sent = sendto(sockfd, &msg, sizeof(msg), 0, 
                          (struct sockaddr*)&mcast_addr, sizeof(mcast_addr));
    
    if (sent < 0) {
        log_error("[ERREUR] Échec envoi CODE 16\n");
        return -1;
    }
    
    // Ajouter la demande à notre liste
    add_cancellation_request(numv, id_disparu, id_emetteur);
    
    verbose_printf("[ENVOI] CODE 30 envoyé: annulation transaction NUMV=%u, superviseur disparu ID=%u\n", 
                 numv, id_disparu);
    
    return 0;
}

// Fonction pour envoyer un message CODE 31 (annulation de sa propre demande)
int send_code31(int sockfd, uint32_t id_emetteur, uint32_t numv) {
    MsgCode31 msg;
    struct sockaddr_in6 mcast_addr = {0};
    
    // Préparer l'adresse multicast
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &mcast_addr.sin6_addr);
    
    // Préparer le message
    msg.code = 31;
    msg.id_emetteur = htonl(id_emetteur);
    msg.numv = htonl(numv);
    
    // Signer le message
    unsigned char to_sign[9]; // code + id_emetteur + numv
    to_sign[0] = 31;
    memcpy(to_sign + 1, &msg.id_emetteur, 4);
    memcpy(to_sign + 5, &msg.numv, 4);
    
    unsigned char signature[SIG_SIZE];
    size_t sig_len = 0;
    sign_message(to_sign, 9, signature, &sig_len);
    
    msg.lsig = htons((uint16_t)sig_len);
    memcpy(msg.sig, signature, sig_len);
    
    // Envoyer le message
    ssize_t sent = sendto(sockfd, &msg, sizeof(msg), 0, 
                          (struct sockaddr*)&mcast_addr, sizeof(mcast_addr));
    
    if (sent < 0) {
        log_error("[ERREUR] Échec envoi CODE 17\n");
        return -1;
    }
    
    // Désactiver notre demande
    deactivate_cancellation_request(numv, id_emetteur);
    
    verbose_printf("[ENVOI] CODE 31 envoyé: annulation de notre demande pour NUMV=%u\n", numv);
    
    return 0;
}

// Fonction pour traiter un message CODE 30 reçu
void handle_code30(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    if (len < sizeof(MsgCode30)) {
        verbose_printf("[ERREUR] Message CODE 30 trop court\n");
        return;
    }
    
    MsgCode30 *msg = (MsgCode30 *)buf;
    uint32_t id_emetteur = ntohl(msg->id_emetteur);
    uint32_t id_disparu = ntohl(msg->id_disparu);
    uint32_t numv = ntohl(msg->numv);
    
    // Vérifier si le message est valide (signature, etc.)
    // TODO: Implémenter la vérification de signature
    
    verbose_printf("[RECU] CODE 30: annulation transaction NUMV=%u, superviseur disparu ID=%u, émetteur ID=%u\n", 
                 numv, id_disparu, id_emetteur);
    
    // Vérifier si nous avons déjà une demande active pour cette vente
    bool notre_demande_active = false;
    for (int i = 0; i < nb_cancellation_requests; i++) {
        if (cancellation_requests[i].numv == numv && 
            cancellation_requests[i].id_demandeur == mon_id && 
            cancellation_requests[i].active) {
            notre_demande_active = true;
            break;
        }
    }
    
    if (notre_demande_active) {
        // Nous avons déjà fait une demande pour cette vente
        if (mon_id < id_emetteur) {
            // Notre ID est plus petit, ignorer la demande de l'autre pair
            verbose_printf("[INFO] Notre ID (%u) est plus petit que l'émetteur (%u), ignorons sa demande\n", 
                         mon_id, id_emetteur);
        } else {
            // Notre ID est plus grand, valider le message de l'autre pair et annuler notre demande
            verbose_printf("[INFO] Notre ID (%u) est plus grand que l'émetteur (%u), validons sa demande\n", 
                         mon_id, id_emetteur);
            
            // Annuler notre demande
            send_code31(src->sin6_port, mon_id, numv);
        }
    } else {
        // Nous n'avons pas de demande active pour cette vente
        // Ajouter la demande à notre liste
        add_cancellation_request(numv, id_disparu, id_emetteur);
        
        // Marquer la vente comme annulée dans notre liste locale
        for (int i = 0; i < nb_ventes_actives; i++) {
            if (ventes_actives[i].numero_vente == numv && 
                ventes_actives[i].id_superviseur == id_disparu) {
                ventes_actives[i].active = false;
                printf("[INFO] Vente NUMV=%u annulée: superviseur ID=%u disparu\n", 
                       numv, id_disparu);
                break;
            }
        }
    }
}

// Fonction pour traiter un message CODE 31 reçu
void handle_code31(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src;
    (void)peerlist;
    if (len < sizeof(MsgCode31)) {
        verbose_printf("[ERREUR] Message CODE 31 trop court\n");
        return;
    }
    
    MsgCode31 *msg = (MsgCode31 *)buf;
    uint32_t id_emetteur = ntohl(msg->id_emetteur);
    uint32_t numv = ntohl(msg->numv);
    
    // Vérifier si le message est valide (signature, etc.)
    // TODO: Implémenter la vérification de signature
    
    verbose_printf("[RECU] CODE 31: annulation de demande pour NUMV=%u, émetteur ID=%u\n", 
                 numv, id_emetteur);
    
    // Mettre à jour notre liste de demandes
    for (int i = 0; i < nb_cancellation_requests; i++) {
        if (cancellation_requests[i].numv == numv && 
            cancellation_requests[i].id_demandeur == id_emetteur && 
            cancellation_requests[i].active) {
            cancellation_requests[i].active = false;
            verbose_printf("[INFO] Demande d'annulation de ID=%u pour NUMV=%u désactivée\n", 
                         id_emetteur, numv);
            break;
        }
    }
}

// Fonction pour vérifier périodiquement si un superviseur est toujours actif
void check_supervisors(int udp_sock, PeerList *peerlist) {
    // Only log if we have active sales to check
    bool has_active_sales = false;
    for (int i = 0; i < nb_ventes_actives; i++) {
        if (ventes_actives[i].active && ventes_actives[i].id_superviseur != mon_id) {
            has_active_sales = true;
            break;
        }
    }
    
    if (mode_verbeux && has_active_sales) {
        printf("[DEBUG CS] check_supervisors called with active sales\n");
    }
    (void)peerlist; // éviter warning si non utilisé
    time_t now = time(NULL);
    
    for (int i = 0; i < nb_ventes_actives; i++) {
        // Ne vérifier que les ventes actives dont nous ne sommes pas le superviseur
        if (ventes_actives[i].active && 
            ventes_actives[i].id_superviseur != mon_id) {
            
            // Vérifier si le dernier heartbeat du superviseur est trop ancien (>10s)
            if (mode_verbeux) {
                printf("[DEBUG CS] Checking sale NUMV=%u, SUPER_ID=%u: now=%ld, last_hb=%ld, diff=%ld\n",
                       ventes_actives[i].numero_vente, ventes_actives[i].id_superviseur,
                       (long)now, (long)ventes_actives[i].dernier_heartbeat_superviseur, (long)(now - ventes_actives[i].dernier_heartbeat_superviseur));
            }
            if (now - ventes_actives[i].dernier_heartbeat_superviseur > 10) {
                // Le superviseur n'est plus actif
                verbose_printf("[ALERTE] Superviseur ID=%u de la vente NUMV=%u n'est plus actif\n", 
                             ventes_actives[i].id_superviseur, ventes_actives[i].numero_vente);
                
                // Vérifier si nous avons déjà une demande active pour cette vente
                bool demande_existante = false;
                for (int j = 0; j < nb_cancellation_requests; j++) {
                    if (cancellation_requests[j].numv == ventes_actives[i].numero_vente && 
                        cancellation_requests[j].active) {
                        demande_existante = true;
                        break;
                    }
                }
                
                if (!demande_existante) {
                    // Envoyer un message CODE 30 pour annuler la transaction
                    if (mode_verbeux) {
                    printf("[DEBUG CS] Timeout for SUPER_ID=%u on NUMV=%u. Sending CODE 30.\n", ventes_actives[i].id_superviseur, ventes_actives[i].numero_vente);
                }
                send_code30(udp_sock, mon_id, ventes_actives[i].id_superviseur, ventes_actives[i].numero_vente);
                    printf("[INFO] Superviseur ID=%u de la vente NUMV=%u disparu, transaction annulée\n", 
                           ventes_actives[i].id_superviseur, ventes_actives[i].numero_vente);
                    // Désactiver la vente pour stopper le spam
                    ventes_actives[i].active = 0;
                }
            }
        }
    }
}
