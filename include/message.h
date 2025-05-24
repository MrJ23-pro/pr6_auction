#ifndef MESSAGE_H
#define MESSAGE_H

#include <stdint.h>
#include <netinet/in.h>
#include "peer.h"

// Structure de message générique pour le protocole P2P
#define SIG_SIZE 64

typedef struct __attribute__((packed)) {
    uint8_t code;      // Code du message (3, 4, 5, 7, etc.)
    uint32_t id;       // Identifiant du pair
    uint16_t port;     // Port du pair
    unsigned char signature[SIG_SIZE]; // Signature ED25519
} Message;

// Structures pour CODE 5 et CODE 7 avec clé publique

typedef struct __attribute__((packed)) {
    uint8_t code; // = 5
    uint32_t id;  // ID du pair qui rejoint
    uint16_t port; // Port du pair
    unsigned char pubkey[PUBKEY_SIZE]; // Clé publique du pair
} MsgCode5;

typedef struct __attribute__((packed)) {
    uint8_t code; // = 7
    uint32_t id;  // ID du pair confirmé
    unsigned char pubkey[PUBKEY_SIZE]; // Clé publique du pair
} MsgCode7;

// Prototypes des handlers pour l’adhésion réseau
void handle_code3_discovery(int sockfd, struct sockaddr_in6 *mcast_addr, uint32_t local_id, uint16_t local_port);
void handle_code4_response(int sockfd, struct sockaddr_in6 *dest_addr, uint32_t local_id, uint16_t local_port); // (void)local_id; (void)local_port; dans l'implémentation
void handle_code5_join(int tcp_fd, PeerList *plist, Peer *new_peer);
void handle_code7_finalize(int tcp_fd, Peer *peer);

// Prototypes pour le départ volontaire
void handle_code13(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void send_code13_quit(int sockfd, struct sockaddr_in6 *mcast_addr, PeerList *peerlist);

// Prototypes pour la gestion des pairs ne répondant plus
// CODE 16 : Annulation de transaction suite à la disparition d'un superviseur
void handle_code16(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void send_code16(int sockfd, uint16_t id_disparu, uint32_t numv, PeerList *peerlist);

// CODE 17 : Annulation d'une demande de validation en cas de conflit
void handle_code17(const unsigned char *buf, size_t len, struct sockaddr_in6 *src);
void send_code17(int sockfd, uint32_t numv, PeerList *peerlist);

// CODE 18 : Notification de la disparition d'un pair non superviseur
void handle_code18(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void send_code18(int sockfd, uint16_t id_disparu, PeerList *peerlist);

// --- Définition des tailles maximales (adaptées à la spécification)
#define MAX_MESS_SIZE 256
#define MAX_SIGNATURES 8

// Structure pour CODE 1 : Pair → Superviseur (Q)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 1
    uint32_t id;  // ID du pair P
    uint16_t lmess; // longueur du message mess
    unsigned char mess[MAX_MESS_SIZE]; // message mess
    uint16_t lsig; // longueur de la signature
    unsigned char sig[SIG_SIZE]; // signature du message mess
} MsgCode1;

// Structure pour CODE 2 : Q → Pairs (avec signatures multiples)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 2
    uint32_t id; // ID de Q
    uint16_t lmess;
    unsigned char mess[MAX_MESS_SIZE];
    uint16_t lsig;
    unsigned char sig[SIG_SIZE];
    uint8_t nb; // nombre de pairs ayant signé (hors Q)
    struct {
        uint32_t id;
        uint16_t lsig;
        unsigned char sig[SIG_SIZE];
    } signatures[MAX_SIGNATURES];
} MsgCode2;

// Structure pour CODE 20 : Q → Pairs (signatures supplémentaires)
typedef struct __attribute__((packed)) {
    uint8_t code; // = 20
    uint32_t id; // ID de Q
    uint8_t nb; // nombre de signatures dans ce message
    struct {
        uint32_t id;
        uint16_t lsig;
        unsigned char sig[SIG_SIZE];
    } signatures[MAX_SIGNATURES];
} MsgCode20;

// Prototypes envoi/réception/traitement
int send_code1(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess);
int send_code2(int sockfd, struct sockaddr_in6 *dest, uint32_t id, const unsigned char *mess, uint16_t lmess, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]);
int send_code20(int sockfd, struct sockaddr_in6 *dest, uint32_t id, uint8_t nb, const uint32_t *ids, const uint16_t *lsigs, const unsigned char sigs[][SIG_SIZE]);

void handle_code1(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code2(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);
void handle_code20(const unsigned char *buf, size_t len, struct sockaddr_in6 *src, PeerList *peerlist);

#endif // MESSAGE_H