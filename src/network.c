#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdint.h>
#include <net/if.h>
#include <stdlib.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include "../include/network.h"
#include "log.h"

#define MULTICAST_GROUP "ff02::1" // ✅ Groupe multicast standard IPv6
#define MULTICAST_PORT 1234       // Port multicast


// Crée un socket multicast IPv6
// Crée une socket pour le multicast
// Retourne le fd de la socket ou -1 si erreur
int create_multicast_socket(const char* multicast_ip, int port) {
    int sock = socket(AF_INET6, SOCK_DGRAM, 0);
    if (sock < 0) {
        log_error("[ERREUR] socket() multicast a échoué\n");
        return -1;
    }

    // Option pour réutiliser l'adresse
    int reuse = 1;
    if (setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        log_error("[ERREUR] setsockopt(SO_REUSEADDR) a échoué\n");
        close(sock);
        return -1;
    }

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    addr.sin6_addr = in6addr_any;  // Écoute sur toutes les interfaces

    if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        log_error("[ERREUR] bind() multicast a échoué\n");
        close(sock);
        return -1;
    }

    // Rejoindre le groupe multicast
    struct ipv6_mreq mreq;
    inet_pton(AF_INET6, multicast_ip, &mreq.ipv6mr_multiaddr);
    mreq.ipv6mr_interface = if_nametoindex("eth0"); // Utilise l'interface Ethernet sur Linux
    if (mreq.ipv6mr_interface == 0) {
        log_error("[ERREUR] Interface eth0 introuvable pour le multicast IPv6 !\n");
        close(sock);
        return -1;
    }

    if (setsockopt(sock, IPPROTO_IPV6, IPV6_JOIN_GROUP, &mreq, sizeof(mreq)) < 0) {
        log_error("[ERREUR] setsockopt(IPV6_JOIN_GROUP) a échoué\n");
        close(sock);
        return -1;
    }

    return sock;
}

// Envoie un message multicast
// Envoie un message en multicast
// sock : la socket déjà créée
// msg : les données à envoyer
// ip/port : où envoyer
void send_multicast(int sock, const uint8_t* msg, size_t msg_len, const char* ip, int port) {
    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ip, &addr.sin6_addr);

    sendto(sock, msg, msg_len, 0, (struct sockaddr*)&addr, sizeof(addr));
}

// Crée un serveur TCP IPv6
// Crée un serveur TCP qui écoute sur le port donné
// Si port=0, choisis un port dispo
// Retourne le socket ou -1 si erreur
int create_tcp_server(int* port) {
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error("[ERREUR] socket() TCP a échoué\n");
        return -1;
    }

    int optval = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(*port);
    addr.sin6_addr = in6addr_any;

    if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        log_error("[ERREUR] bind() TCP a échoué\n");
        close(sock);
        return -1;
    }

    // Si port = 0, le système attribue un port libre
    if (*port == 0) {
        socklen_t len = sizeof(addr);
        if (getsockname(sock, (struct sockaddr*)&addr, &len) == 0)
            *port = ntohs(addr.sin6_port);
    }

    if (listen(sock, 5) < 0) {
        log_error("[ERREUR] listen() TCP a échoué\n");
        close(sock);
        return -1;
    }

    return sock;
}


// Connexion TCP à un pair
// Se connecte à un pair en TCP
// Retourne le socket ou -1 si erreur
int connect_to_peer(const char* ipv6_addr, int port) {
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error("[ERREUR] socket() TCP pour connexion a échoué\n");
        return -1;
    }

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ipv6_addr, &addr.sin6_addr);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        log_error("[ERREUR] connect() au pair a échoué\n");
        close(sock);
        return -1;
    }

    return sock;
}

// Initialisation de la bibliothèque OpenSSL
// Initialise OpenSSL (à appeler au début du programme)
void init_openssl(void) {
    SSL_load_error_strings();
    OpenSSL_add_ssl_algorithms();
}

// Nettoyage de la bibliothèque OpenSSL
// Nettoie OpenSSL (à appeler à la fin du programme)
void cleanup_openssl(void) {
    EVP_cleanup();
}

// Création d'un contexte SSL pour le serveur
// Crée le contexte SSL pour le serveur
// À libérer avec SSL_CTX_free
SSL_CTX* create_server_context(void) {
    const SSL_METHOD *method;
    SSL_CTX *ctx;

    method = TLS_server_method();
    ctx = SSL_CTX_new(method);
    if (!ctx) {
        log_error("[ERREUR] Impossible de créer un contexte SSL serveur\n");
        ERR_print_errors_fp(stderr);
        exit(EXIT_FAILURE);
    }

    // Configurer les certificats
 if (SSL_CTX_use_certificate_file(ctx, "keys/certificate.pem", SSL_FILETYPE_PEM) <= 0) {
     log_error("[TLS] Erreur chargement certificat\n");
     ERR_print_errors_fp(stderr);
     exit(EXIT_FAILURE);
 }

    if (SSL_CTX_use_PrivateKey_file(ctx, "keys/key.pem", SSL_FILETYPE_PEM) <= 0) {
        log_error("[TLS] Erreur chargement clé privée\n");
        ERR_print_errors_fp(stderr);
        exit(EXIT_FAILURE);
    }

    return ctx;
}

// Création d'un contexte SSL pour le client
SSL_CTX *create_client_context(void) {
    const SSL_METHOD *method;
    SSL_CTX *ctx;

    method = TLS_client_method();
    ctx = SSL_CTX_new(method);
    if (!ctx) {
        log_error("[TLS] Impossible de créer un contexte SSL client\n");
        ERR_print_errors_fp(stderr);
        exit(EXIT_FAILURE);
    }

    return ctx;
}

// Création d'un serveur TLS
// Crée un serveur TLS qui écoute sur le port
// Si port=0, choisis un port dispo
// Retourne le socket ou -1 si erreur
int create_tls_server(int* port, SSL_CTX **ctx) {
    int server_socket = create_tcp_server(port);
    if (server_socket < 0) {
        return -1;
    }

    *ctx = create_server_context();
    return server_socket;
}

// Accepte une connexion et setup le TLS
// server_socket : le socket qui écoute
// ctx : le contexte SSL
// retourne la connexion ou NULL si erreur
TLSConnection *accept_tls_connection(int server_socket, SSL_CTX *ctx) {
    struct sockaddr_in6 addr;
    socklen_t len = sizeof(addr);
    
    // Accepte la connexion TCP
    int client_socket = accept(server_socket, (struct sockaddr*)&addr, &len);
    if (client_socket < 0) {
        log_error("[TLS] Erreur accept() socket\n");
        return NULL;
    }

    // Alloue et setup la structure de connexion
    TLSConnection *conn = malloc(sizeof(TLSConnection));
    if (!conn) {
        log_error("[TLS] malloc échoué pour TLSConnection\n");
        close(client_socket);
        return NULL;
    }

    conn->socket = client_socket;
    conn->ctx = ctx;
    conn->ssl = SSL_new(ctx);
    SSL_set_fd(conn->ssl, client_socket);

    // Fait le handshake SSL
    if (SSL_accept(conn->ssl) <= 0) {
        log_error("[TLS] SSL_accept échoué\n");
        ERR_print_errors_fp(stderr);
        SSL_free(conn->ssl);
        close(client_socket);
        free(conn);
        return NULL;
    }

    return conn;
}

// Connexion TLS à un pair
TLSConnection *connect_tls_to_peer(const char* ipv6_addr, int port) {
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
        log_error("[TLS] socket() échoué pour connexion pair\n");
        return NULL;
    }

    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_port = htons(port);
    inet_pton(AF_INET6, ipv6_addr, &addr.sin6_addr);

    if (connect(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        log_error("[TLS] connect() échoué vers le pair\n");
        close(sock);
        return NULL;
    }

    TLSConnection *conn = malloc(sizeof(TLSConnection));
    if (!conn) {
        log_error("[TLS] malloc échoué pour TLSConnection\n");
        close(sock);
        return NULL;
    }

    conn->socket = sock;
    conn->ctx = create_client_context();
    conn->ssl = SSL_new(conn->ctx);
    SSL_set_fd(conn->ssl, sock);

    if (SSL_connect(conn->ssl) <= 0) {
        log_error("[TLS] SSL_connect échoué\n");
        ERR_print_errors_fp(stderr);
        SSL_free(conn->ssl);
        SSL_CTX_free(conn->ctx);
        close(sock);
        free(conn);
        return NULL;
    }

    return conn;
}

// Lire des données via TLS
// Lit des données depuis une connexion TLS
// Comme un read() normal mais avec TLS
int tls_read(TLSConnection *conn, void *buffer, size_t len) {
    return SSL_read(conn->ssl, buffer, len);
}

// Écrire des données via TLS
// Écrit des données dans une connexion TLS
// Comme un write() normal mais avec TLS
int tls_write(TLSConnection *conn, const void *buffer, size_t len) {
    return SSL_write(conn->ssl, buffer, len);
}

// Fermer une connexion TLS
// Ferme proprement une connexion TLS
// Libère aussi la mémoire
void tls_close(TLSConnection *conn) {
    if (!conn) return;
    
    if (conn->ssl) {
        SSL_shutdown(conn->ssl);
        SSL_free(conn->ssl);
    }
    
    if (conn->socket >= 0) {
        close(conn->socket);
    }
    
    // Ne pas libérer ctx ici car il peut être partagé entre plusieurs connexions
    // Le contexte doit être libéré séparément avec SSL_CTX_free quand il n'est plus nécessaire
    
    free(conn);
}
