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
#include <signal.h>
#include <ctype.h>  // Pour toupper()
#include <pthread.h> // Pour les threads
#include <stdbool.h>

// Variables globales pour le gestionnaire de signal et l'ensemble du programme
int udp_socket_global = -1; // Rendu global pour être accessible depuis peer.c
uint32_t mon_id_global = 0;
bool join_effectue_global = false;
PeerList *peerlist_global = NULL; // Pointeur vers la liste des pairs

// Mutex pour protéger l'accès à la liste des pairs
pthread_mutex_t peerlist_mutex = PTHREAD_MUTEX_INITIALIZER;

// Fonction exécutée par le thread de vérification des pairs inactifs
void* inactive_peers_thread(void* arg) {
    (void)arg; // Éviter l'avertissement de paramètre non utilisé
    
    while (1) {
        // Attendre 5 secondes entre chaque vérification
        sleep(10);
        
        if (!join_effectue_global) {
            continue; // Ne rien faire si JOIN n'a pas été effectué
        }
        
        time_t now = time(NULL);
        int inactive_count = 0;
        
        // Verrouiller le mutex avant d'accéder à la liste des pairs
        pthread_mutex_lock(&peerlist_mutex);
        
        // Vérifier chaque pair pour détecter l'inactivité
        for (int i = 0; i < peerlist_global->count; ++i) {
            if (peerlist_global->peers[i].actif && 
                (now - peerlist_global->peers[i].last_seen) > 90) {
                
                // Marquer le pair comme inactif
                peer_mark_inactive(&peerlist_global->peers[i], peerlist_global);
                inactive_count++;
            }
        }
        
        // Déverrouiller le mutex après avoir accédé à la liste des pairs
        pthread_mutex_unlock(&peerlist_mutex);
        
        if (inactive_count > 0) {
            printf("[INFO] %d pairs inactifs détectés et traités\n", inactive_count);
        }
    }
    
    return NULL;
}

// Fonction exécutée par le thread d'envoi des pings
void* ping_thread(void* arg) {
    (void)arg; // Éviter l'avertissement de paramètre non utilisé
    
    while (1) {
        // Attendre 10 secondes entre chaque envoi de pings
        sleep(10);
        
        if (!join_effectue_global) {
            continue; // Ne rien faire si JOIN n'a pas été effectué
        }
        
        // Verrouiller le mutex avant d'accéder à la liste des pairs
        pthread_mutex_lock(&peerlist_mutex);
        
        // Envoyer des pings à tous les pairs actifs
        peer_ping_all(udp_socket_global, peerlist_global);
        
        // Déverrouiller le mutex après avoir accédé à la liste des pairs
        pthread_mutex_unlock(&peerlist_mutex);
    }
    
    return NULL;
}

// Gestionnaire de signal pour Ctrl+C
void handle_sigint(int sig) {
    if (sig == SIGINT && join_effectue_global && udp_socket_global >= 0) {
        printf("\n[INFO] Interruption détectée (Ctrl+C), envoi du message de départ...\n");
        
        // Préparer l'adresse multicast
        struct sockaddr_in6 mcast_addr = {0};
        mcast_addr.sin6_family = AF_INET6;
        mcast_addr.sin6_port = htons(MULTICAST_PORT);
        inet_pton(AF_INET6, MULTICAST_GROUP, &mcast_addr.sin6_addr);
        
        // Verrouiller le mutex avant d'accéder à la liste des pairs
        pthread_mutex_lock(&peerlist_mutex);
        
        // Utiliser la fonction dédiée pour envoyer le message de départ
        send_code13_quit(udp_socket_global, &mcast_addr, peerlist_global);
        
        // Déverrouiller le mutex après avoir accédé à la liste des pairs
        pthread_mutex_unlock(&peerlist_mutex);
    }
    
    // Terminer le programme
    exit(0);
}

int mode_verbeux = 0;
FILE *log_fp = NULL;
FILE *err_fp = NULL;

#define MCAST_ADDR ENCHERES_IPV6
#define MCAST_PORT ENCHERES_PORT

uint32_t mon_id; // sera généré aléatoirement au démarrage
int mon_tcp_port = 0; // Port d'écoute TCP local (sera rempli dynamiquement)

// Variable pour suivre si JOIN a été effectué
bool join_effectue = false;

// Fonction pour envoyer un ping à tous les pairs après chaque commande locale
void refresh_activity() {
    // Ne rien faire si JOIN n'a pas été effectué
    if (!join_effectue_global) {
        return;
    }
    
    // Mettre à jour notre propre timestamp d'activité
    time_t now = time(NULL);
    
    // Verrouiller le mutex avant d'accéder à la liste des pairs
    pthread_mutex_lock(&peerlist_mutex);
    
    // Mettre à jour notre propre timestamp d'activité dans la liste des pairs
    for (int i = 0; i < peerlist_global->count; ++i) {
        if (peerlist_global->peers[i].id == mon_id) {
            peerlist_global->peers[i].last_seen = now;
            break;
        }
    }
    
    // Déverrouiller le mutex après avoir accédé à la liste des pairs
    pthread_mutex_unlock(&peerlist_mutex);
    
    // Envoyer un ping à tous les pairs pour signaler notre activité
    if (mode_verbeux) {
        verbose_printf("[INFO] Rafraîchissement de l'activité après commande locale\n");
    }
    peer_ping_all(udp_socket_global, peerlist_global);
}
int main(int argc, char *argv[]) {
    printf("[DEBUG] Entrée dans main()\n");
    
    // Générer un ID aléatoire entre 1 et 65535 (sauf 42 qui est réservé pour les tests)
    srand(time(NULL) ^ getpid());
    mon_id = 1 + (rand() % 65534);
    if (mon_id == 42) mon_id = 65535; // Éviter l'ID 42 qui est réservé pour les tests
    printf("[INFO] ID généré pour ce terminal : %u\n", mon_id);
    // L'utilisateur doit explicitement faire JOIN pour rejoindre le système
    join_effectue = false;
    
    // Initialiser les variables globales pour le gestionnaire de signal
    mon_id_global = mon_id;
    join_effectue_global = false;
    
    // Configurer le gestionnaire de signal pour Ctrl+C
    signal(SIGINT, handle_sigint);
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
    
    // Mettre à jour la variable globale pour le gestionnaire de signal
    udp_socket_global = udp_sock;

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

    printf("Prêt. Commandes : JOIN , START <article> <prix>, BID <numv> <prix>, QUIT\n");
    fflush(log_fp);

    fd_set readfds;
    char cmd[128];
    PeerList peerlist;
    peerlist_init(&peerlist);
    
    // Initialiser la variable globale pour le gestionnaire de signal et les threads
    peerlist_global = &peerlist;
    retry_init();
    
    // Utiliser la constante TIMEOUT définie dans peer.h (10 secondes)
    #define PING_INTERVAL 10   // Fréquence des pings (toutes les 10 secondes)
    
    // Créer les threads pour la vérification des pairs inactifs et l'envoi des pings
    pthread_t inactive_thread, ping_thread_id;
    if (pthread_create(&inactive_thread, NULL, inactive_peers_thread, NULL) != 0) {
        log_error("[ERREUR] Impossible de créer le thread de vérification des pairs inactifs\n");
        close(udp_sock);
        return 1;
    }
    
    if (pthread_create(&ping_thread_id, NULL, ping_thread, NULL) != 0) {
        log_error("[ERREUR] Impossible de créer le thread d'envoi des pings\n");
        close(udp_sock);
        return 1;
    }
    
    printf("[INFO] Threads de vérification des pairs inactifs et d'envoi des pings créés avec succès\n");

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
        
        // La gestion des pings et des pairs inactifs est maintenant gérée par des threads dédiés
        
        // Nous n'avons plus besoin d'afficher un message ici, car la fonction peerlist_actually_remove_inactive
        // affiche déjà un message pour chaque pair supprimé
        // Tick relance UDP CODE 4/7
        retry_tick(udp_sock);
    
        superviseur_check_fin_vente();

        // Réception message réseau
        if (FD_ISSET(udp_sock, &readfds)) {
            // Réception d'un message UDP
            struct sockaddr_in6 src;
            socklen_t slen = sizeof(src);
            unsigned char buf[1024];
            ssize_t n = recvfrom(udp_sock, buf, sizeof(buf), 0, (struct sockaddr*)&src, &slen);
            
            // Si l'utilisateur n'a pas fait JOIN, ignorer tous les messages sauf la commande utilisateur
            if (!join_effectue) {
                // Ne rien faire avec les messages réseau tant que JOIN n'est pas effectué
                // Cela empêche complètement le traitement des messages réseau
                continue;
            }
            
            if (n > 0) {
                verbose_printf("[PROTO] handle_peer_protocol appelé\n");
                // Gestion protocoles pairs (PING/ACK/INACTIF)
                handle_peer_protocol(udp_sock, &peerlist, buf, n, &src);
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
                    handle_incoming_bid(buf, n);
                } else if (buf[0] == 10 && n >= 11) {
                   log_info("[RECU] Enchère acceptée (CODE 10)\n");
                } else if (buf[0] == 14 && n >= 11) {
                    log_info("[RECU] Enchère concurrente (CODE 14)\n");
                } else if (buf[0] == 15 && n >= 11) {
                    log_info("[RECU] Enchère invalide (CODE 15)\n");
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
                    
                    // Traiter le message CODE 4 en utilisant la structure Message
                    Message *msg = (Message *)buf;
                    uint32_t id = ntohl(msg->id);
                    uint16_t port = ntohs(msg->port);
                    
                    verbose_printf("[DEBUG] Message CODE 4 reçu avec ID=%u, PORT=%u\n", id, port);
    
    Peer new_peer;
    peer_init(&new_peer, id, src.sin6_addr, port, NULL);
    if (id == mon_id) {
        verbose_printf("[INFO] Ignoré notre propre ID dans CODE 4\n");
    } else if (peerlist_add(&peerlist, &new_peer) == 0) {
        log_info("[PEER] Pair ID=%u ajouté à la liste (port=%u)\n", id, port);
        // Afficher le message uniquement si l'utilisateur a fait JOIN
        if (join_effectue) {
            printf("[INFO] Pair ID=%u a rejoint le système\n", id);
            
            // Envoyer un CODE 4 en réponse pour assurer une découverte bidirectionnelle
            handle_code4_response(udp_sock, &src, mon_id, mon_tcp_port);
            verbose_printf("[INFO] Envoi d'un CODE 4 de confirmation au pair ID=%u\n", id);
        }
    } else {
        log_error("[PEER] Erreur : liste de pairs pleine\n");
    }
                } else if (buf[0] == 7 && n >= 12) {
                    // CODE 7 reçu : acquitte toute relance CODE 7 en attente de ce pair
                    retry_ack(7, &src);
                    log_info("[RECU] Confirmation TCP reçue (CODE 7)\n");
                } else if (buf[0] == 11 && n >= 11) {
                    // CODE 11 reçu : annonce de fin de vente
                    uint32_t numv;
                    uint16_t id;
                    uint32_t prix;
                    memcpy(&id, buf+1, 2); id = ntohs(id);
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    
                    // Marquer la vente comme inactive dans notre liste locale
                    for (int i = 0; i < nb_ventes_actives; ++i) {
                        if (ventes_actives[i].numero_vente == numv) {
                            ventes_actives[i].code11_envoye = true;
                            ventes_actives[i].derniere_activite = time(NULL);
                            printf("[INFO] Annonce de fin de vente reçue pour NUMV=%u\n", numv);
                            break;
                        }
                    }
                } else if (buf[0] == 12 && n >= 11) {
                    // CODE 12 reçu : vente terminée
                    uint32_t numv;
                    uint16_t gagnant;
                    uint32_t prix;
                    // L'ID du gagnant est aux octets 1-2
                    memcpy(&gagnant, buf+1, 2); gagnant = ntohs(gagnant);
                    // Le numéro de vente est aux octets 3-6
                    memcpy(&numv, buf+3, 4); numv = ntohl(numv);
                    // Le prix est aux octets 7-10
                    memcpy(&prix, buf+7, 4); prix = ntohl(prix);
                    
                    // Marquer la vente comme inactive dans notre liste locale
                    for (int i = 0; i < nb_ventes_actives; ++i) {
                        if (ventes_actives[i].numero_vente == numv) {
                            ventes_actives[i].code12_envoye = true;
                            ventes_actives[i].active = false; // Marquer comme inactive
                            ventes_actives[i].derniere_activite = time(NULL);
                            // Mettre à jour l'ID du meilleur enchérisseur avec l'ID du gagnant reçu
                            ventes_actives[i].id_meilleur_encherisseur = gagnant;
                            printf("[INFO] Vente NUMV=%u terminée, prix final=%u, gagnant=%u\n", 
                                   numv, prix, gagnant);
                            break;
                        }
                    }
                } else if (buf[0] == 5) {
                    // CODE 5 reçu : ping d'un pair
                    // Accepter les pings au format court (1 octet) ou complet (7 octets)
                    if (n >= 1) {
                        // Extraire l'ID du pair qui a envoyé le ping (si format complet)
                        uint32_t ping_id = 0;
                        if (n >= 7) {
                            // Format complet : extraire l'ID aux octets 1-4
                            memcpy(&ping_id, buf+1, 4);
                            ping_id = ntohl(ping_id);
                            if (mode_verbeux) {
                                verbose_printf("[PING] Reçu de pair ID=%u (format complet)\n", ping_id);
                            }
                        }
                        
                        // Mettre à jour le last_seen du pair qui nous a pingé
                        Peer *p = peerlist_find_by_addr(&peerlist, &src);
                        if (p != NULL) {
                            p->last_seen = time(NULL);
                            if (mode_verbeux) {
                                verbose_printf("[PROTO] Activité du pair ID=%u mise à jour\n", p->id);
                            }
                        }
                    }
                } else if (buf[0] == 13 && n >= 3) {
                    // CODE 13 reçu : départ volontaire d'un pair
                    handle_code13(buf, n, &src, &peerlist);
                } else if (buf[0] == 16 && n >= 7) {
                    // CODE 16 reçu : annulation de transaction suite à la disparition d'un superviseur
                    handle_code16(buf, n, &src, &peerlist);
                } else if (buf[0] == 17) {
                    // CODE 17 reçu : annulation d'une demande de validation en cas de conflit
                    if (n >= 7) {
                        handle_code17(buf, n, &src);
                    } else {
                        verbose_printf("[RECU] Message CODE 17 trop court (len=%zd)\n", n);
                    }
                } else if (buf[0] == 18 && n >= 3) {
                    // CODE 18 reçu : notification de la disparition d'un pair non superviseur
                    handle_code18(buf, n, &src, &peerlist);
                } else if (buf[0] == 3 && n < 7) {
                    // Ignorer les messages CODE 3 malformés (probablement des fragments)
                    if (mode_verbeux) {
                        verbose_printf("[RECU] Message CODE 3 malformé ignoré (longueur=%zd)\n", n);
                    }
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
        join_effectue_global = true; // Mettre à jour la variable globale pour le gestionnaire de signal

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
        if (est_superviseur_actif(mon_id)) {
    printf("[ERREUR] Vous êtes déjà superviseur d'une enchère active. Vous ne pouvez pas en créer une nouvelle.\n");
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
        vente.duree_expiration = T3_TIMEOUT;
        vente.code11_envoye = false;
        vente.code12_envoye = false;
        strcpy(vente.nom_produit, nom_produit);
        ajouter_vente(&vente);
        
        // Afficher des messages informatifs sur la vente
        printf("[SALE] Vente lancée NUMV=%u à %d€ pour '%s'\n", numv, prix, nom_produit);
        printf("[SUPERVISOR] Je suis superviseur de cette vente\n");
        
        log_info("[ENVOYE] START envoyé pour '%s' au prix initial de %d\n", nom_produit, prix);
        
        // Rafraîchir l'activité après la commande START
        refresh_activity();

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
        
        // Rafraîchir l'activité après la commande BID
        refresh_activity();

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
        
        // Rafraîchir l'activité après la commande SHOW
        refresh_activity();

    } else if (strncmp(cmd_upper, "QUIT", 4) == 0) {
        // Envoyer un message CODE 13 pour informer les autres pairs que nous quittons volontairement
        if (join_effectue) {
            // Préparer l'adresse multicast
            struct sockaddr_in6 mcast_addr = {0};
            mcast_addr.sin6_family = AF_INET6;
            mcast_addr.sin6_port = htons(MULTICAST_PORT);
            inet_pton(AF_INET6, MULTICAST_GROUP, &mcast_addr.sin6_addr);
            
            // Utiliser la fonction dédiée pour envoyer le message de départ
            send_code13_quit(udp_sock, &mcast_addr, &peerlist);
        }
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

