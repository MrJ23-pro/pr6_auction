#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include "auction.h"
#include "network.h"
#include "message.h"
#include "peer.h"
#include "crypto.h"
#include "protocol.h"
#include "integrity.h"
#include <time.h>
#include <net/if.h>
#include "retry.h"
#include <stdarg.h>  // pour vfprintf
#include "log.h"
#include <ctype.h> // pour toupper


int mode_verbeux = 0;
FILE *log_fp = NULL;
FILE *err_fp = NULL;

#define MCAST_ADDR ENCHERES_IPV6
#define MCAST_PORT ENCHERES_PORT
#define TIMEOUT 30  // Augmenté de 10 à 30 secondes
#define PING_INTERVAL 10  // Augmenté de 5 à 10 secondes

uint32_t mon_id; // sera généré aléatoirement au démarrage
int mon_tcp_port = 0; // Port d'écoute TCP local (sera rempli dynamiquement)

// Variable pour suivre si JOIN a été effectué
bool join_effectue = false;

// Déclaration anticipée de la fonction
bool is_supervisor_active(uint16_t supervisor_id);

PeerList peerlist;


int main(int argc, char *argv[]) {
    printf("[DEBUG] Entrée dans main()\n");
    
    // Générer un ID aléatoire entre 1 et 65535 (sauf 42 qui est réservé pour les tests)
    srand(time(NULL) ^ getpid());
    mon_id = 1 + (rand() % 65534);
    if (mon_id == 42) mon_id = 65535; // Éviter l'ID 42 qui est réservé pour les tests
    printf("[INFO] ID généré pour ce terminal : %u\n", mon_id);
    printf("[INFO] Rejoint le système via pair ID=%u\n", mon_id);
    // Vérifie si --verbose est activé
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--verbose") == 0) {
            mode_verbeux = 1;
            break;
        }
    }

    log_info("[SYSTEM] Fichiers de logs ouverts avec succès.\n");

    // Initialisation d'OpenSSL pour TLS
    init_openssl();
    
    // Initialisation du système de vérification d'intégrité
    integrity_init();
    
    // Génère une paire de clés ED25519 si besoin
    generate_ed25519_keypair();

    int udp_sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (udp_sock < 0) { log_error("[ERREUR] Échec création socket UDP\n"); return 1; }

    // Réutilisation d'adresse
    int reuse = 1;
    setsockopt(udp_sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(udp_sock, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#endif

    // Bind sur le port multicast
    struct sockaddr_in6 addr = {0};
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(MCAST_PORT);
    addr.sin6_addr = in6addr_any;
    if (bind(udp_sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
       log_error("[ERREUR] bind() échoué\n"); close(udp_sock); return 1;
    }

    // Rejoindre le groupe multicast
    struct ipv6_mreq mreq;
   inet_pton(AF_INET6, MCAST_ADDR, &mreq.ipv6mr_multiaddr);
unsigned int iface = if_nametoindex("enp0s3");
if (iface == 0) iface = if_nametoindex("wlp3s0");
if (iface == 0) iface = if_nametoindex("eth0");
if (iface == 0) {
    fprintf(stderr, "[ERREUR] Aucune interface réseau valide trouvée pour le multicast IPv6 !\n");
    close(udp_sock);
    return 1;
}
mreq.ipv6mr_interface = iface;

    if (mreq.ipv6mr_interface == 0) {
        log_error("[ERREUR] Interface eth0 introuvable pour le multicast IPv6 !\n");
        close(udp_sock);
        return 1;
    }
    if (setsockopt(udp_sock, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq, sizeof(mreq)) < 0) {
        log_error("[ERREUR] setsockopt(IPV6_JOIN_GROUP) échoué\n"); close(udp_sock); return 1;
    }

    log_info("Prêt. Commandes : JOIN , START <prix>, BID <numv> <prix>, QUIT\n");
    fflush(log_fp);

    fd_set readfds;
    char cmd[128];
    peerlist_init(&peerlist);
    time_t last_ping = time(NULL);
    retry_init();

    // Création du serveur TLS au lieu de TCP
    SSL_CTX *server_ctx = NULL;
    int tls_sock = create_tls_server(&mon_tcp_port, &server_ctx);
    log_info("[INFO] TLS sock = %d, port = %d\n", tls_sock, mon_tcp_port);
    if (tls_sock < 0) {
        log_error("[ERREUR] Erreur création socket TLS\n");
        close(udp_sock);
        return 1;
    }
   log_info("[INFO] Serveur TLS écoute sur le port %d\n", mon_tcp_port);

    // Vérifie si --verbose est activé
for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--verbose") == 0) {
        mode_verbeux = 1;
        break;
    }
}

// Ouvre les fichiers de log
log_fp = fopen("log.txt", "a");
err_fp = fopen("error.txt", "a");
setvbuf(log_fp, NULL, _IOLBF, 0); // Ligne-buffering (flush à chaque \n)
setvbuf(err_fp, NULL, _IOLBF, 0);
if (!log_fp || !err_fp) {
    log_error("[ERREUR] Ouverture des fichiers de logs échouée\n");
    return 1;
}



    while (1) {
        FD_ZERO(&readfds);
        FD_SET(udp_sock, &readfds);
        FD_SET(0, &readfds); // stdin

        int maxfd = udp_sock;
        FD_SET(tls_sock, &readfds);
        if (tls_sock > maxfd) maxfd = tls_sock;        
        struct timeval tv;
        tv.tv_sec = 1; tv.tv_usec = 0;
        if (select(maxfd+1, &readfds, NULL, NULL, &tv) < 0) break;

        // Gestion du ping/timeout pairs (toutes les secondes)
        time_t now = time(NULL);
        if (now - last_ping >= PING_INTERVAL) {
            peer_ping_all(udp_sock, &peerlist);
            last_ping = now;
        }
        for (int i = 0; i < peerlist.count; ++i) {
            if (peerlist.peers[i].actif && (now - peerlist.peers[i].last_seen) > 3) { // Réduit à 3 secondes au lieu de TIMEOUT
                // Vérifier si ce pair est superviseur d'une vente active
                if (pair_est_superviseur(peerlist.peers[i].id)) {
                    if (mode_verbeux) {
                        verbose_printf("[PEER] Pair %u est superviseur de ventes actives, maintenu actif\n", peerlist.peers[i].id);
                    }
                    // Déjà actif, on le maintient actif
                    continue;     // on ne le marque pas inactif
                }
                
                // Vérifier si ce pair a des ventes en cours ou est impliqué dans une vente active
                bool a_des_ventes = false;
                int ventes_count = 0;
                
                // Vérifier si ce pair est superviseur d'une vente active
                bool est_superviseur = pair_est_superviseur(peerlist.peers[i].id);
                
                // Vérifier si ce pair est superviseur ou enchérisseur dans une vente active
                for (int j = 0; j < nb_ventes_actives; j++) {
                    if (ventes_actives[j].active) {
                        ventes_count++;
                        if (ventes_actives[j].id_superviseur == peerlist.peers[i].id ||
                            ventes_actives[j].id_meilleur_encherisseur == peerlist.peers[i].id) {
                            a_des_ventes = true;
                            if (mode_verbeux) {
                                verbose_printf("[PEER] Pair %u impliqué dans vente %u, maintenu actif\n", 
                                              peerlist.peers[i].id, ventes_actives[j].numero_vente);
                            }
                            break;
                        }
                    }
                }
                
                // Si aucune vente active n'est trouvée, vérifier si le pair était récemment actif
                if (!a_des_ventes && ventes_count == 0 && (now - peerlist.peers[i].last_seen) < TIMEOUT * 2) {
                    // Donner un délai de grâce après la fin de toutes les ventes
                    a_des_ventes = true;
                    verbose_printf("[PEER] Pair %u maintenu actif (délai de grâce après ventes)\n", 
                                  peerlist.peers[i].id);
                }
                
                if (!a_des_ventes) {
                    // Marquer le pair comme inactif
                    peer_mark_inactive(&peerlist.peers[i]);
                    
                    // Envoyer CODE 18 (notification d'inactivité)
                    unsigned char msg[3];
                    msg[0] = 18;
                    uint16_t id_n = htons(peerlist.peers[i].id);
                    memcpy(msg+1, &id_n, 2);
                    sendto(udp_sock, msg, sizeof(msg), 0, 
                          (struct sockaddr*)&peerlist.peers[i].addr, 
                          sizeof(peerlist.peers[i].addr));
                    verbose_printf("[PROTO] Pair %u inactif, CODE 18 envoyé\n", 
                                  peerlist.peers[i].id);
                    
                    // Vérifier si ce pair était superviseur de ventes actives
                    if (est_superviseur) {
                        verbose_printf("[VENTE] Superviseur %u inactif, envoi de CODE 16 pour ses ventes\n", 
                                      peerlist.peers[i].id);
                                      
                        // Parcourir les ventes dont ce pair est superviseur
                        for (int j = 0; j < nb_ventes_actives; j++) {
                            if (ventes_actives[j].active && ventes_actives[j].id_superviseur == peerlist.peers[i].id) {
                                // Le superviseur est inactif, marquer la vente comme inactive
                                verbose_printf("[VENTE] Clôture de la vente %u\n", ventes_actives[j].numero_vente);
                                
                                // Déterminer le gagnant (meilleur enchérisseur ou superviseur)
                                uint16_t gagnant = ventes_actives[j].id_meilleur_encherisseur ? 
                                                  ventes_actives[j].id_meilleur_encherisseur : ventes_actives[j].id_superviseur;
                                uint32_t prix_final = ventes_actives[j].prix_courant ? 
                                                    ventes_actives[j].prix_courant : ventes_actives[j].prix_initial;
                                
                                // Marquer la vente comme inactive
                                ventes_actives[j].active = false;
                                
                                // Envoyer CODE 16 pour notifier les autres pairs
                                send_code_16(peerlist.peers[i].id, ventes_actives[j].numero_vente);
                                
                                // Informer les autres pairs
                                verbose_printf("[VENTE] Clôture forcée de la vente %u, gagnant=%u, prix=%u\n", 
                                              ventes_actives[j].numero_vente, gagnant, prix_final);
                            }
                        }
                    }
                    // Nettoyer les ventes inactives après avoir marqué un superviseur comme inactif
                    extern void nettoyer_ventes_inactives();
                    nettoyer_ventes_inactives();
                } else {
                    verbose_printf("[PEER] Pair %u a des ventes en cours, maintenu actif\n", 
                                  peerlist.peers[i].id);
                    // Mise à jour forcée du last_seen pour éviter de futures vérifications
                    peerlist.peers[i].last_seen = now;
                }
            }
        }
        // Tick relance UDP CODE 4/7
        retry_tick(udp_sock);
        // ✅ Tick pour vérifier les ventes à clôturer
        superviseur_check_fin_vente();
        // Nettoyer périodiquement les ventes inactives
        extern void nettoyer_ventes_inactives();
        nettoyer_ventes_inactives();

        // Réception message réseau
        if (FD_ISSET(udp_sock, &readfds)) {
            unsigned char buf[64];
            struct sockaddr_in6 src;
            socklen_t slen = sizeof(src);
            ssize_t n = recvfrom(udp_sock, buf, sizeof(buf), 0, (struct sockaddr*)&src, &slen);
            if (n > 0) {
                verbose_printf("[PROTO] handle_peer_protocol appelé\n");
                
                // Mise à jour automatique du last_seen pour tout pair qui communique
                Peer *p = peerlist_find_by_addr(&peerlist, &src);
                if (p) {
                    p->last_seen = time(NULL);
                    p->actif = 1; // Marquer comme actif tout pair qui communique
                    verbose_printf("[PEER] Communication reçue de %u, marqué actif\n", p->id);
                }
                
                // Gestion protocoles pairs (PING/ACK/INACTIF)
                handle_peer_protocol(udp_sock, &peerlist, buf, n, &src);

                if (buf[0] == 17) {
                    Peer *p = peerlist_find_by_addr(&peerlist, &src);
                    if (p) {
                        p->last_seen = time(NULL);
                        p->actif = 1;
                        verbose_printf("[PROTO] ACK reçu, last_seen mis à jour pour ID=%u\n", p->id);
                    }
                }
                
                // --- Gestion consensus (messages signés)
                if (buf[0] == 1) {
                    handle_code1(buf, n, &src, &peerlist);
                } else if (buf[0] == 2) {
                    handle_code2(buf, n, &src, &peerlist);
                } else if (buf[0] == 20) {
                    handle_code20(buf, n, &src, &peerlist);
                } else if (buf[0] == 8 && n >= 12) { // Au moins 12 octets (11 + 1 caractère pour le nom)
                    uint16_t id; uint32_t numv, prix;
                    memcpy(&id, buf+1, 2); id = ntohs(id);
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    
                    // Récupérer le nom du produit (après les 11 premiers octets)
                    char nom_produit[64] = "";
                    if (n > 11) {
                        strncpy(nom_produit, (char*)(buf + 11), sizeof(nom_produit) - 1);
                        nom_produit[sizeof(nom_produit) - 1] = '\0'; // S'assurer que la chaîne est terminée
                    }
                    
                    // Vérifier si cette enchère existe déjà dans notre liste
                    bool enchereExisteDeja = false;
                    for (int i = 0; i < nb_ventes_actives; ++i) {
                        if (ventes_actives[i].numero_vente == numv || 
                            (ventes_actives[i].id_superviseur == id && 
                             ventes_actives[i].prix_initial == prix && 
                             time(NULL) - ventes_actives[i].derniere_activite < 5)) {
                            // C'est probablement notre propre enchère qui revient
                            enchereExisteDeja = true;
                            if (mode_verbeux)
                                verbose_printf("[INFO] Ignoré enchère déjà existante NUMV=%u\n", numv);
                            break;
                        }
                    }
                    
                    // Si c'est une nouvelle enchère, l'ajouter
                    if (!enchereExisteDeja) {
                        Auction vente;
                        vente.numero_vente = numv;
                        vente.id_superviseur = id;
                        vente.prix_initial = prix;
                        vente.prix_courant = prix;
                        vente.id_meilleur_encherisseur = 0;
                        vente.active = 1;
                        vente.derniere_activite = time(NULL);
                        vente.duree_expiration = 30;
                        vente.code11_envoye = false;
                        vente.code12_envoye = false;
                        // Utiliser le nom du produit reçu ou générer un nom par défaut si vide
                        if (nom_produit[0] != '\0') {
                            strncpy(vente.nom_produit, nom_produit, sizeof(vente.nom_produit) - 1);
                            vente.nom_produit[sizeof(vente.nom_produit) - 1] = '\0';
                        } else {
                            snprintf(vente.nom_produit, sizeof(vente.nom_produit), "Produit #%u", numv);
                        }
                        ajouter_vente(&vente);
                        
                        // Afficher un message informatif sur la vente reçue
                        printf("[SALE] Nouvelle vente NUMV=%u à %d€ de Pair ID=%u pour '%s'\n", numv, prix, id, vente.nom_produit);
                        
                        if (mode_verbeux)
                            verbose_printf("[RECU] START: NUMV=%u ID=%u PRIX=%u PRODUIT='%s' (ajouté à ventes_actives)\n", 
                                         numv, id, prix, vente.nom_produit);
                    }
                }else if (buf[0] == 9 && n >= 11) {
                    // BID reçu : déléguer au module auction
                    handle_incoming_bid(buf, n, &peerlist);
                } else if (buf[0] == 10 && n >= 11) {
                   log_info("[RECU] Enchère acceptée (CODE 10)\n");
                } else if (buf[0] == 11 && n >= 11) {
                    // CODE 11 reçu (début de clôture de vente)
                    handle_code_11(buf, n);
                    // Nettoyer les ventes inactives après avoir reçu un CODE11
                    nettoyer_ventes_inactives();
                } else if (buf[0] == 12 && n >= 11) {
                    // CODE 12 reçu (fin de vente)
                    handle_code_12(buf, n);
                    // Nettoyer les ventes inactives après avoir reçu un CODE12
                    nettoyer_ventes_inactives();
                } else if (buf[0] == 14 && n >= 11) {
                    log_info("[RECU] Enchère concurrente (CODE 14)\n");
                } else if (buf[0] == 15 && n >= 11) {
                    log_info("[RECU] Enchère invalide (CODE 15)\n");
                } else if (buf[0] == 16 && n >= 7) {
                    handle_code_16(buf, n);
                } else if (buf[0] == 3 && n >= 7) { // Correction : 7 octets minimum pour Message
                    char addr_str[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, &src.sin6_addr, addr_str, sizeof(addr_str));
                    log_info("[RECU] Découverte reçue (JOIN, CODE 3) depuis %s\n", addr_str);
                } else if (buf[0] == 4 && n >= 7) { // Correction : 7 octets minimum pour Message
                    // CODE 4 reçu : acquitte toute relance CODE 4 en attente de ce pair
                    retry_ack(4, &src);
                    char addr_str[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, &src.sin6_addr, addr_str, sizeof(addr_str));
                    log_info("[RECU] Réponse à JOIN reçue (CODE 4) depuis %s\n", addr_str);
                    // 🔽 Nouveau : ajoute le pair à la liste
    uint32_t id;
    uint16_t port;
    memcpy(&id, buf + 1, 4); id = ntohl(id);
    memcpy(&port, buf + 5, 2); port = ntohs(port);
    
    Peer new_peer;
    peer_init(&new_peer, id, src.sin6_addr, port, NULL);
    if (peerlist_add(&peerlist, &new_peer) == 0) {
        log_info("[PEER] Pair ID=%u ajouté à la liste (port=%u)\n", id, port);
        printf("[INFO] Pair ID=%u a rejoint le système\n", id);
    } else {
        log_error("[PEER] Erreur : liste de pairs pleine\n");
    }
                } else if (buf[0] == 7 && n >= 12) {
                    // CODE 7 reçu : acquitte toute relance CODE 7 en attente de ce pair
                    retry_ack(7, &src);
                    log_info("[RECU] Confirmation TCP reçue (CODE 7)\n");
                } else {
                    verbose_printf("[RECU] Message inconnu (code=%d, len=%zd)\n", buf[0], n);
                }
            }
        }

        if (FD_ISSET(tls_sock, &readfds)) {
            // Accepter une connexion TLS entrante
            TLSConnection *conn = accept_tls_connection(tls_sock, server_ctx);
            if (conn) {
                log_info("[TLS] Connexion TLS acceptée\n");
                unsigned char buffer[1024];
                ssize_t n = tls_read(conn, buffer, sizeof(buffer));
                if (n > 0) {
                    verbose_printf("[TLS] Message reçu (%zd octets), CODE=%d\n", n, buffer[0]);
                    // TODO Sprint 3 : traiter CODE 5/7
                }
                tls_close(conn);
            } else {
                log_error("[ERREUR] Échec de l'acceptation de la connexion TLS\n");
            }
        }
        

        // Commande utilisateur
if (FD_ISSET(0, &readfds)) {
    if (!fgets(cmd, sizeof(cmd), stdin)) break;

    // Convertir la commande en majuscules pour la rendre insensible à la casse
    char cmd_upper[128];
    strncpy(cmd_upper, cmd, sizeof(cmd_upper));
    cmd_upper[sizeof(cmd_upper)-1] = '\0'; // S'assurer que la chaîne est terminée
    
    // Convertir en majuscules
    for (int i = 0; cmd_upper[i]; i++) {
        cmd_upper[i] = toupper(cmd_upper[i]);
    }

    if (strncmp(cmd_upper, "JOIN", 4) == 0) {
        // Vérifier si un paramètre est fourni pour JOIN (numéro de vente spécifique)
        uint32_t vente_specifique = 0;
        if (sscanf(cmd+5, "%u", &vente_specifique) == 1) {
            printf("[INFO] Tentative de rejoindre la vente spécifique NUMV=%u\n", vente_specifique);
            // TODO: Implémenter la logique pour rejoindre une vente spécifique
            // Pour l'instant, on fait un JOIN normal
        }
        
        log_info("-> Découverte du réseau (JOIN)...\n");
        struct sockaddr_in6 mcast_addr = {0};
        mcast_addr.sin6_family = AF_INET6;
        mcast_addr.sin6_port = htons(MCAST_PORT);
        inet_pton(AF_INET6, MCAST_ADDR, &mcast_addr.sin6_addr);
        handle_code3_discovery(udp_sock, &mcast_addr, mon_id, MCAST_PORT);
        retry_add(4, &mcast_addr, mon_id, MCAST_PORT);
        log_info("Message CODE 3 envoyé (JOIN) + relance CODE 4 armée\n");
        
        // Marquer que JOIN a été effectué
        join_effectue = true;

    } else if (strncmp(cmd_upper, "START", 5) == 0) {
        // Vérifier si JOIN a été effectué
        if (!join_effectue) {
            printf("[ERREUR] Vous devez d'abord rejoindre le réseau avec la commande JOIN\n");
            continue;
        }
        
        char nom_produit[64] = "";
        int prix = 0;
        
        // Extraire le nom du produit (entre guillemets) et le prix
        char *debut_nom = strchr(cmd, '"');
        if (debut_nom) {
            // Format: START "Nom du produit" prix
            char *fin_nom = strchr(debut_nom + 1, '"');
            if (fin_nom) {
                size_t longueur = fin_nom - debut_nom - 1;
                if (longueur < sizeof(nom_produit)) {
                    strncpy(nom_produit, debut_nom + 1, longueur);
                    nom_produit[longueur] = '\0';
                    prix = atoi(fin_nom + 1);
                }
            }
        } else {
            // Format ancien: START prix
            prix = atoi(cmd + 6);
            strcpy(nom_produit, "Produit sans nom");
        }
        
        if (prix <= 0) {
            log_info("Usage: START \"Nom du produit\" <prix>\n");
            continue;
        }
        
        // Création d'une nouvelle enchère
        // Le numéro de vente sera généré par broadcast_auction_start
        // et retourné pour être utilisé localement
        uint32_t numv = broadcast_auction_start(udp_sock, mon_id, prix, nom_produit);
        
        // Création de l'enchère locale avec le même numéro
        Auction vente;
        vente.numero_vente = numv;
        vente.id_superviseur = mon_id;
        vente.prix_initial = prix;
        vente.prix_courant = prix;
        vente.id_meilleur_encherisseur = 0;
        vente.active = true;
        vente.derniere_activite = time(NULL);
        vente.duree_expiration = 30;
        vente.code11_envoye = false;
        vente.code12_envoye = false;
        strcpy(vente.nom_produit, nom_produit);
        ajouter_vente(&vente);
        
        // Afficher des messages informatifs sur la vente
        printf("[SALE] Vente lancée NUMV=%u à %d€ pour '%s'\n", numv, prix, nom_produit);
        printf("[SUPERVISOR] Je suis superviseur de cette vente\n");
        
        log_info("[ENVOYE] START envoyé pour '%s' au prix initial de %d\n", nom_produit, prix);

    } else if (strncmp(cmd_upper, "BID", 3) == 0) {
        // Vérifier si JOIN a été effectué
        if (!join_effectue) {
            printf("[ERREUR] Vous devez d'abord rejoindre le réseau avec la commande JOIN\n");
            continue;
        }
        
        uint32_t numv, prix;
        if (sscanf(cmd+4, "%u %u", &numv, &prix) != 2) {
            log_info("Usage: BID <numv> <prix>\n");
            continue;
        }
        
        // Vérifier si l'utilisateur est le superviseur de cette vente
        bool est_superviseur = false;
        for (int i = 0; i < nb_ventes_actives; ++i) {
            if (ventes_actives[i].numero_vente == numv && ventes_actives[i].id_superviseur == mon_id) {
                est_superviseur = true;
                break;
            }
        }
        
        if (est_superviseur) {
            printf("Erreur: Vous ne pouvez pas enchérir sur votre propre vente (NUMV=%u)\n", numv);
            continue;
        }
        
        broadcast_bid(udp_sock, mon_id, numv, prix);
        log_info("[ENVOYE] BID envoyé\n");

    } else if (strncmp(cmd_upper, "SHOW", 4) == 0) {
        // Vérifier si JOIN a été effectué
        if (!join_effectue) {
            printf("[ERREUR] Vous devez d'abord rejoindre le réseau avec la commande JOIN\n");
            continue;
        }
        
        printf("=== Enchères actives ===\n");
        int nb_affichees = 0;
        for (int i = 0; i < nb_ventes_actives; ++i) {
            Auction* v = &ventes_actives[i];
            if (!v->active) continue;
            printf("NUMV=%u | PRODUIT='%s' | PRIX=%u | SUP=%u | MEILLEUR=%u | CODE11=%s | CODE12=%s | Dernière activité=%lds\n",
                   v->numero_vente,
                   v->nom_produit,
                   v->prix_courant,
                   v->id_superviseur,
                   v->id_meilleur_encherisseur,
                   v->code11_envoye ? "OUI" : "NON",
                   v->code12_envoye ? "OUI" : "NON",
                   time(NULL) - v->derniere_activite);
            nb_affichees++;
        }
        if (nb_affichees == 0) {
            printf("Aucune enchère active.\n");
        }

    } else if (strncmp(cmd_upper, "QUIT", 4) == 0) {
        break;

    } else {
        log_info("Commande inconnue.\n");
    }
}

    }

    // Libération des ressources
    close(udp_sock);
    close(tls_sock);
    if (server_ctx) {
        SSL_CTX_free(server_ctx);
    }
    
    // Nettoyage du système d'intégrité
    integrity_cleanup();
    
    // Nettoyage d'OpenSSL
    cleanup_openssl();
    
    if (log_fp) fclose(log_fp);
if (err_fp) fclose(err_fp);

log_info("Fermeture du programme. Bye.\n");
return 0;

}

