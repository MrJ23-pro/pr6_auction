#include "../include/peer.h"
#include "../include/auction.h"
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include "../include/log.h"

// Variables externes déclarées dans main.c
extern uint32_t mon_id;
extern int mon_tcp_port;
extern int mode_verbeux;

// Envoie un PING (CODE 5) à un pair
void peer_send_ping(int udp_sock, Peer *p) {
    // Créer un message complet pour le ping (avec ID)
    uint8_t buffer[7] = {0}; // Code (1) + ID (4) + Port (2)
    
    // Remplir le buffer avec les données du message
    buffer[0] = 5; // CODE 5 pour les pings
    
    // Convertir l'ID en format réseau (big-endian)
    uint32_t id_network = htonl(mon_id);
    memcpy(buffer + 1, &id_network, sizeof(id_network));
    
    // Convertir le port en format réseau (big-endian)
    uint16_t port_network = htons(mon_tcp_port);
    memcpy(buffer + 5, &port_network, sizeof(port_network));
    
    // Envoyer le message
    sendto(udp_sock, buffer, sizeof(buffer), 0, (struct sockaddr*)&(p->addr), sizeof(p->addr));
    
    // Mettre à jour le timestamp du dernier ping
    p->last_ping = time(NULL);
    
    if (mode_verbeux) {
        // verbose_printf("[PING] Envoyé à pair ID=%u (format complet)\n", p->id);
    }
}

// Marque un pair comme inactif et vérifie s'il est superviseur d'une vente
void peer_mark_inactive(Peer *p, PeerList *plist) {
    extern int udp_socket_global; // Socket UDP global déclaré dans main.c
    p->actif = 0;
    printf("[INFO] Pair ID=%u a quitté le système (inactif)\n", p->id);
    verbose_printf("[PEER] Pair ID=%u marqué comme inactif\n", p->id);
    
    // Vérifier si ce pair est un superviseur d'une vente active
    extern int nb_ventes_actives;
    extern Auction ventes_actives[];
    
    printf("[DEBUG] Vérification si le pair inactif ID=%u est superviseur d'une vente\n", p->id);
    printf("[DEBUG] Nombre de ventes actives: %d\n", nb_ventes_actives);
    
    bool est_superviseur = false;
    uint32_t vente_supervisee = 0;
    
    // Parcourir les ventes actives pour vérifier si ce pair est un superviseur
    for (int j = 0; j < nb_ventes_actives; ++j) {
        printf("[DEBUG] Vente %d: NUMV=%u, SUP=%u, active=%d\n", 
               j, ventes_actives[j].numero_vente, ventes_actives[j].id_superviseur, ventes_actives[j].active);
        
        if (ventes_actives[j].active && ventes_actives[j].id_superviseur == p->id) {
            est_superviseur = true;
            vente_supervisee = ventes_actives[j].numero_vente;
            // Marquer la vente comme inactive
            ventes_actives[j].active = 0; // 0 pour inactif
            printf("[DEBUG] Pair ID=%u est superviseur de la vente NUMV=%u, vente marquée comme inactive\n", 
                   p->id, vente_supervisee);
            break;
        }
    }
    
    if (est_superviseur) {
        // Si c'est un superviseur, envoyer un CODE 16 (annulation de transaction)
        extern void send_code16(int sockfd, uint16_t id_disparu, uint32_t numv, PeerList *peerlist);
        send_code16(udp_socket_global, p->id, vente_supervisee, plist);
        printf("[PROTO] Superviseur %u inactif, vente %u annulée, CODE 16 envoyé\n", 
               p->id, vente_supervisee);
    } else {
        // Sinon, envoyer un CODE 18 (notification de pair inactif)
        extern void send_code18(int sockfd, uint16_t id_disparu, PeerList *peerlist);
        send_code18(udp_socket_global, p->id, plist);
        printf("[PROTO] Pair %u inactif, CODE 18 envoyé\n", p->id);
    }
}

// Vérifie si un pair est actif en fonction de son dernier temps d'activité
int peer_is_active(Peer *p) {
    time_t now = time(NULL);
    return (now - p->last_seen) <= TIMEOUT;
}

// Supprime les pairs inactifs de la liste
// Retourne le nombre de pairs supprimés
// Note: Cette fonction ne supprime plus immédiatement les pairs inactifs
// pour permettre de vérifier d'abord s'ils sont superviseurs d'une vente
int peerlist_remove_inactive(PeerList *plist, uint16_t mon_id) {
    int removed = 0;    
    int i = 0;
    
    // Compter le nombre de pairs inactifs pour le rapport
    for (i = 0; i < plist->count; i++) {
        // Ne pas compter notre propre ID
        if (plist->peers[i].id == mon_id) {
            continue;
        }
        
        // Si le pair est inactif, l'ajouter au compteur
        if (!plist->peers[i].actif) {
            removed++;
        }
    }
    
    // Ne plus supprimer les pairs inactifs ici
    // Cela sera fait plus tard, après avoir vérifié s'ils sont superviseurs
    
    return removed;
}

// Supprime réellement les pairs inactifs de la liste
// À appeler après avoir vérifié s'ils sont superviseurs
void peerlist_actually_remove_inactive(PeerList *plist, uint16_t mon_id) {
    int i = 0;
    
    while (i < plist->count) {
        // Ne pas supprimer notre propre ID
        if (plist->peers[i].id == mon_id) {
            i++;
            continue;
        }
        
        // Si le pair est inactif, le supprimer de la liste
        if (!plist->peers[i].actif) {
            // Afficher un message indiquant que le pair a été supprimé
            verbose_printf("[PEERLIST] Pair ID=%u supprimé de la liste\n", plist->peers[i].id);
            
            // Décaler tous les éléments suivants vers la gauche
            for (int j = i; j < plist->count - 1; j++) {
                plist->peers[j] = plist->peers[j + 1];
            }
            
            // Décrémenter le compteur de pairs
            plist->count--;
            
            // Ne pas incrémenter i car nous avons décalé les éléments
        } else {
            i++;
        }
    }
}

// Boucle utilitaire pour pinger tous les pairs actifs
void peer_ping_all(int udp_sock, PeerList *plist) {
    time_t now = time(NULL);
    for (int i = 0; i < plist->count; ++i) {
        // Ne pas pinger soi-même
        if (plist->peers[i].id == mon_id) {
            // Mise à jour de last_seen pour éviter de se marquer comme inactif
            plist->peers[i].last_seen = now;
            continue;
        }
        
        if (plist->peers[i].actif) {
            // N'envoyer un ping que si le dernier ping a été envoyé il y a plus de 5 secondes
            // ou si c'est un nouveau pair (last_ping == 0)
            if (plist->peers[i].last_ping == 0 || (now - plist->peers[i].last_ping) > 5) {
                peer_send_ping(udp_sock, &plist->peers[i]);
                plist->peers[i].last_ping = now;
                // verbose_printf("[PING ALL] Ping pair ID=%u\n", plist->peers[i].id);
            }
        }
    }
}

// Recherche un Peer par adresse
Peer* peerlist_find_by_addr(PeerList *plist, struct sockaddr_in6 *addr) {
    for (int i = 0; i < plist->count; ++i) {
        if (memcmp(&plist->peers[i].addr, addr, sizeof(struct sockaddr_in6)) == 0)
            return &plist->peers[i];
    }
    return NULL;
}

// Initialise une PeerList vide
void peerlist_init(PeerList *plist) {
    plist->count = 0;
}

// Initialise un Peer avec id, ip, port, pubkey optionnelle
void peer_init(Peer *p, uint32_t id, struct in6_addr ip, uint16_t port, const unsigned char *pubkey) {
    memset(&(p->addr), 0, sizeof(p->addr));
    p->addr.sin6_family = AF_INET6;
    p->addr.sin6_addr = ip;
    p->addr.sin6_port = htons(port);
    
    // Initialiser last_seen et last_ping avec le temps actuel
    // pour éviter que le pair ne soit marqué comme inactif trop rapidement
    time_t now = time(NULL);
    p->last_seen = now;
    p->last_ping = now;  // Déjà considéré comme pingé
    
    p->actif = 1;
    p->id = id;
    p->ip = ip;
    p->port = port;
    if (pubkey) memcpy(p->pubkey, pubkey, PUBKEY_SIZE);
    else memset(p->pubkey, 0, PUBKEY_SIZE);
}

// Ajoute un Peer à la PeerList (retourne 0 si succès, -1 si plein)
int peerlist_add(PeerList *plist, const Peer *p) {
    // Vérifie si le pair existe déjà (même ID ou même adresse)
    for (int i = 0; i < plist->count; ++i) {
        if (plist->peers[i].id == p->id ||
            memcmp(&plist->peers[i].addr, &p->addr, sizeof(struct sockaddr_in6)) == 0) {
            verbose_printf("[PEERLIST] Pair ID=%u déjà dans la liste, pas ajouté\n", p->id);
            return -1;
        }
    }

    if (plist->count >= MAX_PEERS) return -1;
    plist->peers[plist->count++] = *p;
    verbose_printf("[PEERLIST] Pair ID=%u ajouté à la liste\n", p->id);
    return 0;
}


// Recherche un Peer par id dans la PeerList (retourne pointeur ou NULL)
Peer *peerlist_find_by_id(PeerList *plist, uint32_t id) {
    for (int i = 0; i < plist->count; ++i) {
        if (plist->peers[i].id == id) return &plist->peers[i];
    }
    return NULL;
}

// Initialise le pair local à partir de l'ID, IP et port
void create_local_peer(Peer *local, uint32_t id, struct in6_addr ip, int port) {
    peer_init(local, id, ip, port, NULL);
}
