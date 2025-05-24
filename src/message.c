#include "../include/message.h"
#include "../include/peer.h"
#include "../include/integrity.h"
#include "../include/auction.h"

#include <string.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <assert.h>
#include "log.h"
#include <string.h>  // pour strerror()
#include <errno.h>

// Définition des constantes pour le multicast (identiques à celles dans auction.c)
#define ENCHERES_PORT 12345     // Port pour les messages de vente


extern int mon_tcp_port; // Port TCP local du serveur
extern uint32_t mon_id;       // ID du pair
extern int mode_verbeux;


// CODE 3 : Envoi d'une demande de découverte (multicast)
void handle_code3_discovery(int sockfd, struct sockaddr_in6 *mcast_addr, uint32_t local_id, uint16_t local_port)
{
    Message msg = {0};
    assert(mcast_addr != NULL);
    msg.code = 3;
    msg.id = htonl(local_id);
    msg.port = htons(local_port);
    ssize_t sent = sendto(sockfd, &msg, sizeof(msg), 0, (struct sockaddr *)mcast_addr, sizeof(*mcast_addr));
    if (sent != sizeof(msg)) {
        extern int mode_verbeux;
        if (mode_verbeux) log_error("[ERREUR] sendto (CODE 3)\n");
    }
}

// CODE 4 : Réponse à une découverte (unicast)
void handle_code4_response(int sockfd, struct sockaddr_in6 *dest_addr, uint32_t local_id, uint16_t local_port)
{
    (void)local_id;
    (void)local_port;
    Message msg = {0};
    assert(dest_addr != NULL);
    msg.code = 4;

    // 🟡 Utilise les bonnes valeurs globales
    msg.id = htonl(mon_id);
    msg.port = htons(mon_tcp_port);
    verbose_printf("[DEBUG] Envoi CODE 4 avec port TCP = %u\n", mon_tcp_port);

    ssize_t sent = sendto(sockfd, &msg, sizeof(msg), 0, (struct sockaddr *)dest_addr, sizeof(*dest_addr));
    if (sent != sizeof(msg)) {
        extern int mode_verbeux;
        if (mode_verbeux) log_error("[ERREUR] sendto (CODE 4)\n");
    }
}


// CODE 5 : Ajout d'un pair à la PeerList (intégration via TCP)
void handle_code5_join(int tcp_fd, PeerList *plist, Peer *new_peer)
{
    peerlist_add(plist, new_peer);
    // Envoie une confirmation (CODE 7) avec la clé publique
    MsgCode7 msg = {0};
    msg.code = 7;
    msg.id = new_peer->id;
    memcpy(msg.pubkey, new_peer->pubkey, PUBKEY_SIZE);
    send(tcp_fd, &msg, sizeof(msg), 0);
}

// Handler réception CODE 5 (depuis le buffer réseau)
void handle_code5_receive(const unsigned char *buf, size_t len, PeerList *plist) {
    if (len < sizeof(MsgCode5)) {
        log_error("[CODE5] Message trop court\n");
        return;
    }
    MsgCode5 msg = {0};
    memcpy(&msg, buf, sizeof(MsgCode5));
    uint32_t id = ntohl(msg.id);
    
    // Vérification de l'intégrité de l'ID et de la clé
    if (integrity_is_id_used(id)) {
        // L'ID existe déjà, vérifier si la clé a changé
        int result = integrity_check_key_change(id, msg.pubkey);
        if (result != INTEGRITY_OK) {
            log_error("[ALERTE] %s pour ID %u\n", integrity_error_string(result), id);
            // On pourrait envoyer un message de rejet ici
            return;
        }
    }
    
    // Enregistrer le pair dans le système d'intégrité
    int result = integrity_register_peer(id, msg.pubkey);
    if (result != INTEGRITY_OK) {
        log_error("[ALERTE] %s pour ID %u\n", integrity_error_string(result), id);
        // On pourrait envoyer un message de rejet ici
        return;
    }
    
    // Créer et ajouter le pair à la liste
    Peer p = {0};
    p.id = id;
    p.port = ntohs(msg.port);
    memcpy(p.pubkey, msg.pubkey, PUBKEY_SIZE);
    
    // Affiche la clé publique reçue pour debug
    if (mode_verbeux) {
        verbose_printf("[DEBUG] CODE5: Clé publique reçue: ");
        for (int i = 0; i < PUBKEY_SIZE; ++i) verbose_printf("%02x", msg.pubkey[i]);
        verbose_printf("\n");
    }
    
    peerlist_add(plist, &p);
}

// Handler réception CODE 7 (depuis le buffer réseau)
void handle_code7_receive(const unsigned char *buf, size_t len, PeerList *plist) {
    if (len < sizeof(MsgCode7)) {
        log_error("[CODE7] Message trop court\n");
        return;
    }
    MsgCode7 msg = {0};
    memcpy(&msg, buf, sizeof(MsgCode7));
    Peer *p = peerlist_find_by_id(plist, ntohl(msg.id));
    if (!p) {
        Peer np = {0};
        np.id = ntohl(msg.id);
        memcpy(np.pubkey, msg.pubkey, PUBKEY_SIZE);
        peerlist_add(plist, &np);
        p = peerlist_find_by_id(plist, np.id);
    } else {
        memcpy(p->pubkey, msg.pubkey, PUBKEY_SIZE);
    }
    verbose_printf("[DEBUG] CODE7: Clé publique reçue: ");
    for (int i = 0; i < PUBKEY_SIZE; ++i) verbose_printf("%02x", msg.pubkey[i]);
    verbose_printf("\n");
}

// CODE 7 : Finalisation de l'intégration (confirmation via TCP)
void handle_code7_finalize(int tcp_fd, Peer *peer)
{
    // Envoie CODE 7 avec la clé publique
    MsgCode7 msg = {0};
    msg.code = 7;
    msg.id = peer->id;
    memcpy(msg.pubkey, peer->pubkey, PUBKEY_SIZE);
    send(tcp_fd, &msg, sizeof(msg), 0);
}

// ==========================
// CODE 1 : Pair → Superviseur (Q)
// ==========================
#include "../include/crypto.h"

int send_code1(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess) {
    MsgCode1 msg = {0};
    msg.code = 1;
    msg.id = htonl(id);
    msg.lmess = htons(lmess);
    memcpy(msg.mess, mess, lmess);
    // Signature
    msg.lsig = SIG_SIZE;
    size_t sig_len = SIG_SIZE;
    if (!sign_message(mess, lmess, msg.sig, &sig_len)) {
        log_error("[CODE1] Erreur signature\n");
        return -1;
    }
    msg.lsig = htons(sig_len);
    ssize_t len = 1 + 4 + 2 + lmess + 2 + sig_len;
    unsigned char buf[1 + 4 + 2 + MAX_MESS_SIZE + 2 + SIG_SIZE];
    memcpy(buf, &msg.code, 1);
    memcpy(buf + 1, &msg.id, 4);
    memcpy(buf + 5, &msg.lmess, 2);
    memcpy(buf + 7, msg.mess, lmess);
    memcpy(buf + 7 + lmess, &msg.lsig, 2);
    memcpy(buf + 9 + lmess, msg.sig, sig_len);
    ssize_t sent = sendto(sockfd, buf, len, 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent != len) {
        log_error("[ERREUR] sendto (CODE 1)\n");
        return -1;
    }
    if (mode_verbeux) verbose_printf("[ENVOYE CODE1] ID=%u, LMESS=%u, LSIG=%zu\n", id, lmess, sig_len);
    return 0;
}

void handle_code1(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src;
    if (len < 9) { log_error("[CODE1] Message trop court\n"); return; }
    MsgCode1 msg = {0};
    msg.code = buf[0];
    memcpy(&msg.id, buf+1, 4); msg.id = ntohl(msg.id);
    memcpy(&msg.lmess, buf+5, 2); msg.lmess = ntohs(msg.lmess);
    if (len < 9 + (size_t)msg.lmess) { log_error("[CODE1] Message incomplet\n"); return; }
    memcpy(msg.mess, buf+7, msg.lmess);
    memcpy(&msg.lsig, buf+7+msg.lmess, 2); msg.lsig = ntohs(msg.lsig);
    if (len < 9 + (size_t)msg.lmess) { log_error("[CODE1] Message incomplet\n"); return; }
    memcpy(msg.sig, buf+9+msg.lmess, msg.lsig);
    
    // Récupérer les informations du pair
    Peer *p = peerlist_find_by_id(peerlist, msg.id);
    if (!p) { log_error("[CODE1] Pair inconnu ID=%u\n", msg.id); return; }
    
    // Vérification de l'intégrité de l'ID et de la clé
    int integrity_result = integrity_verify_message(msg.id, p->pubkey, 
                                                  msg.mess, msg.lmess,
                                                  msg.sig, msg.lsig);
    
    if (integrity_result != INTEGRITY_OK) {
        log_error("[ALERTE] %s pour ID %u\n", 
                integrity_error_string(integrity_result), msg.id);
        return;
    }
    
    if (mode_verbeux) verbose_printf("[RECU CODE1] ID=%u, LMESS=%u\n", msg.id, msg.lmess);
    // Traiter le message mess...
}

// ==========================
// CODE 2 : Q → Pairs (avec signatures multiples)
// ==========================

int send_code2(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]) {
    MsgCode2 msg = {0};
    msg.code = 2;
    msg.id = htonl(id);
    msg.lmess = htons(lmess);
    memcpy(msg.mess, mess, lmess);
    msg.lsig = SIG_SIZE;
    size_t sig_len = SIG_SIZE;
    if (!sign_message(mess, lmess, msg.sig, &sig_len)) {
        log_error("[CODE2] Erreur signature Q\n");
        return -1;
    }
    msg.lsig = htons(sig_len);
    msg.nb = nb;
    size_t offset = 0;
    for (int i = 0; i < nb && i < MAX_SIGNATURES; ++i) {
        msg.signatures[i].id = htonl(ids[i]);
        msg.signatures[i].lsig = htons(lsigs[i]);
        memcpy(msg.signatures[i].sig, sigs[i], lsigs[i]);
        offset += 4 + 2 + lsigs[i];
    }
    size_t len = 1 + 4 + 2 + lmess + 2 + sig_len + 1 + offset;
    unsigned char buf[1 + 4 + 2 + MAX_MESS_SIZE + 2 + SIG_SIZE + 1 + MAX_SIGNATURES*(4+2+SIG_SIZE)];
    size_t pos = 0;
    memcpy(buf + pos, &msg.code, 1); pos += 1;
    memcpy(buf + pos, &msg.id, 4); pos += 4;
    memcpy(buf + pos, &msg.lmess, 2); pos += 2;
    memcpy(buf + pos, msg.mess, lmess); pos += lmess;
    memcpy(buf + pos, &msg.lsig, 2); pos += 2;
    memcpy(buf + pos, msg.sig, sig_len); pos += sig_len;
    memcpy(buf + pos, &msg.nb, 1); pos += 1;
    for (int i = 0; i < nb && i < MAX_SIGNATURES; ++i) {
        memcpy(buf + pos, &msg.signatures[i].id, 4); pos += 4;
        memcpy(buf + pos, &msg.signatures[i].lsig, 2); pos += 2;
        memcpy(buf + pos, msg.signatures[i].sig, lsigs[i]); pos += lsigs[i];
    }
    ssize_t sent = sendto(sockfd, buf, len, 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent != len) {
        log_error("[ERREUR] sendto (CODE 2): %s\n", strerror(errno));
        return -1;
    }
    if (mode_verbeux) verbose_printf("[ENVOYE CODE2] ID=%u, NB=%u\n", id, nb);
    return 0;
}

void handle_code2(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src;
    (void)peerlist;
    if (len < 10) { log_error("[CODE2] Message trop court\n"); return; }
    MsgCode2 msg = {0};
    msg.code = buf[0];
    memcpy(&msg.id, buf+1, 4); msg.id = ntohl(msg.id);
    memcpy(&msg.lmess, buf+5, 2); msg.lmess = ntohs(msg.lmess);
    if (len < 10 + (size_t)msg.lmess) { log_error("[CODE2] Message incomplet\n"); return; }
    memcpy(msg.mess, buf+7, msg.lmess);
    memcpy(&msg.lsig, buf+7+msg.lmess, 2); msg.lsig = ntohs(msg.lsig);
    size_t pos = 9 + msg.lmess;
    memcpy(msg.sig, buf+pos, msg.lsig); pos += msg.lsig;
    msg.nb = buf[pos]; pos += 1;
    for (int i = 0; i < msg.nb && i < MAX_SIGNATURES; ++i) {
        memcpy(&msg.signatures[i].id, buf+pos, 4); msg.signatures[i].id = ntohl(msg.signatures[i].id); pos += 4;
        memcpy(&msg.signatures[i].lsig, buf+pos, 2); msg.signatures[i].lsig = ntohs(msg.signatures[i].lsig); pos += 2;
        memcpy(msg.signatures[i].sig, buf+pos, msg.signatures[i].lsig); pos += msg.signatures[i].lsig;
    }
    // Vérification signature Q
    Peer *q = peerlist_find_by_id(peerlist, msg.id);
    if (!q) { log_error("[CODE2] Q inconnu ID=%u\n", msg.id); return; }
    if (!verify_message(msg.mess, msg.lmess, msg.sig, msg.lsig, q->pubkey, PUBKEY_SIZE)) {
        log_error("[CODE2] Signature Q invalide\n");
        return;
    }
    if (mode_verbeux) verbose_printf("[RECU CODE2] ID=%u, NB=%u\n", msg.id, msg.nb);
    // Vérification des signatures des pairs
    for (int i = 0; i < msg.nb && i < MAX_SIGNATURES; ++i) {
        Peer *p = peerlist_find_by_id(NULL, msg.signatures[i].id); // TODO: PeerList
        if (!p) { log_error("[CODE2] Pair inconnu ID=%u\n", msg.signatures[i].id); continue; }
        if (!verify_message(msg.mess, msg.lmess, msg.signatures[i].sig, msg.signatures[i].lsig, p->pubkey, PUBKEY_SIZE)) {
            log_error("[CODE2] Signature pair ID=%u invalide\n", msg.signatures[i].id);
        }
    }
    // Traiter le message mess...
}

// ==========================
// CODE 20 : Q → Pairs (signatures supplémentaires)
// ==========================

int send_code20(int sockfd, struct sockaddr_in6 *dest, uint32_t id, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]) {
    MsgCode20 msg = {0};
    msg.code = 20;
    msg.id = htonl(id);
    msg.nb = nb;
    size_t offset = 0;
    for (int i = 0; i < nb && i < MAX_SIGNATURES; ++i) {
        msg.signatures[i].id = htonl(ids[i]);
        msg.signatures[i].lsig = htons(lsigs[i]);
        memcpy(msg.signatures[i].sig, sigs[i], lsigs[i]);
        offset += 4 + 2 + lsigs[i];
    }
    size_t len = 1 + 4 + 1 + offset;
    unsigned char buf[1 + 4 + 1 + MAX_SIGNATURES*(4+2+SIG_SIZE)];
    size_t pos = 0;
    memcpy(buf + pos, &msg.code, 1); pos += 1;
    memcpy(buf + pos, &msg.id, 4); pos += 4;
    memcpy(buf + pos, &msg.nb, 1); pos += 1;
    for (int i = 0; i < nb && i < MAX_SIGNATURES; ++i) {
        memcpy(buf + pos, &msg.signatures[i].id, 4); pos += 4;
        memcpy(buf + pos, &msg.signatures[i].lsig, 2); pos += 2;
        memcpy(buf + pos, msg.signatures[i].sig, lsigs[i]); pos += lsigs[i];
    }
    ssize_t sent = sendto(sockfd, buf, len, 0, (struct sockaddr *)dest, sizeof(*dest));
    if (sent != len) {
        log_error("[ERREUR] sendto (CODE 20): %s\n", strerror(errno));
        return -1;
    }
    if (mode_verbeux) verbose_printf("[ENVOYE CODE20] ID=%u, NB=%u\n", id, nb);
    return 0;
}

// CODE 13 : Traitement d'un message de départ volontaire
void handle_code13(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src; // Ignorer le paramètre non utilisé
    if (len < 3) {
        verbose_printf("[ERREUR] Message CODE 13 trop court\n");
        return;
    }
    
    // Extraire l'ID du pair qui quitte
    uint16_t id;
    memcpy(&id, buf+1, 2);
    id = ntohs(id);
    
    // Rechercher le pair dans la liste et le marquer comme inactif
    for (int i = 0; i < peerlist->count; ++i) {
        if (peerlist->peers[i].id == id) {
            printf("[INFO] Pair ID=%u a quitté volontairement le système\n", id);
            peer_mark_inactive(&peerlist->peers[i], peerlist);
            break;
        }
    }
}

// CODE 13 : Envoi d'un message de départ volontaire
void send_code13_quit(int sockfd, struct sockaddr_in6 *mcast_addr, PeerList *peerlist) {
    // Préparer le message CODE 13 (départ volontaire)
    unsigned char quit_msg[3];
    quit_msg[0] = 13; // CODE 13
    uint16_t id_net = htons((uint16_t)mon_id); // Convertir mon_id (uint32_t) en uint16_t
    memcpy(quit_msg + 1, &id_net, 2);
    
    // Envoyer le message en multicast (pour compatibilité)
    ssize_t sent = sendto(sockfd, quit_msg, 3, 0, (struct sockaddr*)mcast_addr, sizeof(*mcast_addr));
    if (sent != 3) {
        verbose_printf("[ERREUR] Envoi du message CODE 13 en multicast échoué: %s\n", strerror(errno));
    }
    
    // Envoyer aussi le message directement à chaque pair connu
    int direct_sent = 0;
    
    // Si peerlist est disponible, envoyer directement à chaque pair
    if (peerlist != NULL) {
        for (int i = 0; i < peerlist->count; i++) {
            if (peerlist->peers[i].actif && peerlist->peers[i].id != mon_id) {
                sent = sendto(sockfd, quit_msg, 3, 0, (struct sockaddr*)&peerlist->peers[i].addr, sizeof(peerlist->peers[i].addr));
                if (sent != 3) {
                    verbose_printf("[ERREUR] Envoi du message CODE 13 au pair %u échoué: %s\n", 
                                peerlist->peers[i].id, strerror(errno));
                } else {
                    verbose_printf("[INFO] Message de départ envoyé directement au pair %u\n", peerlist->peers[i].id);
                    direct_sent++;
                }
            }
        }
    }
    
    if (direct_sent > 0) {
        verbose_printf("[INFO] Message de départ envoyé aux autres pairs (%d envoi%s direct%s)\n", 
                     direct_sent, direct_sent > 1 ? "s" : "", direct_sent > 1 ? "s" : "");
    } else {
        verbose_printf("[INFO] Message de départ envoyé aux autres pairs\n");
    }
}

// CODE 17 : Annulation d'une demande de validation en cas de conflit
void handle_code17(const unsigned char *buf, size_t len, struct sockaddr_in6 *src) {
    (void)src; // Éviter l'avertissement de paramètre non utilisé
    if (len < 7) { // 1 byte code + 2 bytes ID pair + 4 bytes numéro vente
        verbose_printf("[ERREUR] Message CODE 17 trop court\n");
        return;
    }
    
    uint16_t id_pair;
    uint32_t numv;
    memcpy(&id_pair, buf + 1, 2);
    memcpy(&numv, buf + 3, 4);
    id_pair = ntohs(id_pair);
    numv = ntohl(numv);
    
    verbose_printf("[RECU] Annulation de la demande de validation du pair ID=%u pour NUMV=%u\n", 
                 id_pair, numv);
    
    // Implémenter la logique pour annuler la demande de validation
    // Cette fonction devrait être appelée lorsqu'un pair avec un ID plus petit a déjà lancé un processus de consensus
}

void send_code17(int sockfd, uint32_t numv, PeerList *peerlist) {
    (void)peerlist; // Éviter l'avertissement de paramètre non utilisé
    unsigned char msg[7];
    msg[0] = 17; // CODE 17
    uint16_t id_net = htons((uint16_t)mon_id);
    uint32_t numv_net = htonl(numv);
    memcpy(msg + 1, &id_net, 2);
    memcpy(msg + 3, &numv_net, 4);
    
    // Préparer l'adresse multicast
    struct sockaddr_in6 mcast_addr = {0};
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &mcast_addr.sin6_addr);
    
    // Envoyer le message en multicast
    ssize_t sent = sendto(sockfd, msg, sizeof(msg), 0, (struct sockaddr*)&mcast_addr, sizeof(mcast_addr));
    if (sent != sizeof(msg)) {
        verbose_printf("[ERREUR] Envoi du message CODE 17 en multicast échoué: %s\n", strerror(errno));
    }
    
    verbose_printf("[INFO] Annulation de ma demande de validation pour NUMV=%u envoyée\n", numv);
}

// CODE 18 : Notification de la disparition d'un pair non superviseur
void handle_code18(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src; // Éviter l'avertissement de paramètre non utilisé
    if (len < 3) { // 1 byte code + 2 bytes ID pair disparu
        verbose_printf("[ERREUR] Message CODE 18 trop court\n");
        return;
    }
    
    uint16_t id_disparu;
    memcpy(&id_disparu, buf + 1, 2);
    id_disparu = ntohs(id_disparu);
    
    verbose_printf("[RECU] Notification de la disparition du pair ID=%u\n", id_disparu);
    
    // Vérifier si nous avons ce pair dans notre liste
    bool deja_traite = false;
    for (int i = 0; i < peerlist->count; ++i) {
        if (peerlist->peers[i].id == id_disparu) {
            // Ne pas traiter à nouveau si le pair est déjà inactif
            if (!peerlist->peers[i].actif) {
                verbose_printf("[INFO] Pair ID=%u déjà marqué comme inactif, ignoré\n", id_disparu);
                deja_traite = true;
                break;
            }
            
            peer_mark_inactive(&peerlist->peers[i], peerlist);
            verbose_printf("[INFO] Pair ID=%u marqué comme inactif\n", id_disparu);
            break;
        }
    }
    
    // Si le pair n'est pas dans notre liste ou a déjà été traité, ne pas propager le message
    if (deja_traite) {
        return;
    }
}

void send_code18(int sockfd, uint16_t id_disparu, PeerList *peerlist) {
    (void)peerlist; // Éviter l'avertissement de paramètre non utilisé
    unsigned char msg[3];
    msg[0] = 18; // CODE 18
    uint16_t id_net = htons(id_disparu);
    memcpy(msg + 1, &id_net, 2);
    
    // Préparer l'adresse multicast
    struct sockaddr_in6 mcast_addr = {0};
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &mcast_addr.sin6_addr);
    
    // Envoyer le message en multicast
    ssize_t sent = sendto(sockfd, msg, sizeof(msg), 0, (struct sockaddr*)&mcast_addr, sizeof(mcast_addr));
    if (sent != sizeof(msg)) {
        verbose_printf("[ERREUR] Envoi du message CODE 18 en multicast échoué: %s\n", strerror(errno));
    }
    
    verbose_printf("[INFO] Notification de la disparition du pair ID=%u envoyée\n", id_disparu);
}

// CODE 16 : Annulation de transaction suite à la disparition d'un superviseur
void handle_code16(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src; // Éviter l'avertissement de paramètre non utilisé
    if (len < 7) { // 1 byte code + 2 bytes ID pair disparu + 4 bytes numéro vente
        verbose_printf("[ERREUR] Message CODE 16 trop court\n");
        return;
    }
    
    uint16_t id_disparu;
    uint32_t numv;
    
    memcpy(&id_disparu, buf + 1, 2);
    memcpy(&numv, buf + 3, 4);
    
    id_disparu = ntohs(id_disparu);
    numv = ntohl(numv);
    
    verbose_printf("[RECU] Annulation de transaction NUMV=%u suite à la disparition du superviseur ID=%u\n", 
               numv, id_disparu);
    
    // Rechercher la vente correspondante et la marquer comme inactive
    extern int nb_ventes_actives;
    extern Auction ventes_actives[];
    
    bool vente_deja_traitee = false;
    for (int i = 0; i < nb_ventes_actives; ++i) {
        if (ventes_actives[i].numero_vente == numv) {
            if (!ventes_actives[i].active) {
                // La vente est déjà inactive, pas besoin de la traiter à nouveau
                verbose_printf("[INFO] Vente NUMV=%u déjà annulée, ignoré\n", numv);
                vente_deja_traitee = true;
                break;
            }
            
            ventes_actives[i].active = 0; // Marquer comme inactive
            printf("[INFO] Vente NUMV=%u annulée suite à la disparition du superviseur ID=%u\n", 
                   numv, id_disparu);
            break;
        }
    }
    
    // Vérifier si nous avons ce pair dans notre liste
    bool pair_deja_traite = false;
    for (int i = 0; i < peerlist->count; ++i) {
        if (peerlist->peers[i].id == id_disparu) {
            // Ne pas traiter à nouveau si le pair est déjà inactif
            if (!peerlist->peers[i].actif) {
                verbose_printf("[INFO] Pair ID=%u déjà marqué comme inactif, ignoré\n", id_disparu);
                pair_deja_traite = true;
                break;
            }
            
            peer_mark_inactive(&peerlist->peers[i], peerlist);
            verbose_printf("[INFO] Pair ID=%u marqué comme inactif (superviseur disparu)\n", id_disparu);
            break;
        }
    }
    
    // Si la vente et le pair ont déjà été traités, ne pas propager le message
    if (vente_deja_traitee && pair_deja_traite) {
        return;
    }
}

void send_code16(int sockfd, uint16_t id_disparu, uint32_t numv, PeerList *peerlist) {
    unsigned char msg[7];
    msg[0] = 16; // CODE 16
    uint16_t id_net = htons(id_disparu);
    uint32_t numv_net = htonl(numv);
    memcpy(msg + 1, &id_net, 2);
    memcpy(msg + 3, &numv_net, 4);
    
    // Préparer l'adresse multicast
    struct sockaddr_in6 mcast_addr = {0};
    mcast_addr.sin6_family = AF_INET6;
    mcast_addr.sin6_port = htons(ENCHERES_PORT);
    inet_pton(AF_INET6, ENCHERES_IPV6, &mcast_addr.sin6_addr);
    
    // Envoyer le message en multicast
    ssize_t sent = sendto(sockfd, msg, sizeof(msg), 0, (struct sockaddr*)&mcast_addr, sizeof(mcast_addr));
    if (sent != sizeof(msg)) {
        verbose_printf("[ERREUR] Envoi du message CODE 16 en multicast échoué: %s\n", strerror(errno));
    }
    
    // Envoyer aussi le message directement à chaque pair connu
    int direct_sent = 0;
    
    // Si peerlist est disponible, envoyer directement à chaque pair
    if (peerlist != NULL) {
        for (int i = 0; i < peerlist->count; i++) {
            if (peerlist->peers[i].actif && peerlist->peers[i].id != mon_id) {
                sent = sendto(sockfd, msg, sizeof(msg), 0, (struct sockaddr*)&peerlist->peers[i].addr, sizeof(peerlist->peers[i].addr));
                if (sent != sizeof(msg)) {
                    verbose_printf("[ERREUR] Envoi du message CODE 16 au pair %u échoué: %s\n", 
                                peerlist->peers[i].id, strerror(errno));
                } else {
                    direct_sent++;
                }
            }
        }
    }
    
    verbose_printf("[INFO] Annulation de transaction NUMV=%u suite à la disparition du superviseur ID=%u envoyée\n", 
                 numv, id_disparu);
}

void handle_code20(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist) {
    (void)src;
    (void)peerlist;
    if (len < 6) { log_error("[CODE20] Message trop court\n"); return; }
    MsgCode20 msg = {0};
    msg.code = buf[0];
    memcpy(&msg.id, buf+1, 4); msg.id = ntohl(msg.id);
    msg.nb = buf[5];
    size_t pos = 6;
    for (int i = 0; i < msg.nb && i < MAX_SIGNATURES; ++i) {
        memcpy(&msg.signatures[i].id, buf+pos, 4); msg.signatures[i].id = ntohl(msg.signatures[i].id); pos += 4;
        memcpy(&msg.signatures[i].lsig, buf+pos, 2); msg.signatures[i].lsig = ntohs(msg.signatures[i].lsig); pos += 2;
        memcpy(msg.signatures[i].sig, buf+pos, msg.signatures[i].lsig); pos += msg.signatures[i].lsig;
    }
    if (mode_verbeux) verbose_printf("[RECU CODE20] ID=%u, NB=%u\n", msg.id, msg.nb);
    // Vérification des signatures des pairs
    for (int i = 0; i < msg.nb && i < MAX_SIGNATURES; ++i) {
        Peer *p = peerlist_find_by_id(NULL, msg.signatures[i].id); // TODO: PeerList
        if (!p) { log_error("[CODE20] Pair inconnu ID=%u\n", msg.signatures[i].id); continue; }
        // Ici, le message à vérifier doit être connu (ex: stocké localement)
        // if (!verify_message(...)) ...
    }
    // Traiter les signatures reçues...
}