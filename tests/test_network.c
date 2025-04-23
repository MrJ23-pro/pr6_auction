#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <getopt.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>

#include "../include/network.h"
#include "../include/protocol.h"

#define BUF_SIZE 1024

int get_local_ipv6(struct in6_addr *ipv6_addr, char *iface_name) {
    struct ifaddrs *ifaddr, *ifa;
    if (getifaddrs(&ifaddr) == -1) {
        perror("getifaddrs");
        return -1;
    }

    for (ifa = ifaddr; ifa; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr &&
            ifa->ifa_addr->sa_family == AF_INET6 &&
            !(ifa->ifa_flags & IFF_LOOPBACK)) {

            struct sockaddr_in6 *addr = (struct sockaddr_in6 *)ifa->ifa_addr;
            *ipv6_addr = addr->sin6_addr;
            strncpy(iface_name, ifa->ifa_name, IFNAMSIZ);
            freeifaddrs(ifaddr);
            return 0;
        }
    }

    freeifaddrs(ifaddr);
    fprintf(stderr, "Aucune adresse IPv6 non-loopback trouvée\n");
    return -1;
}

int main(int argc, char *argv[]) {
    int id = 0;
    int tcp_port = 0;

    struct option long_options[] = {
        {"id", required_argument, NULL, 'i'},
        {"port", required_argument, NULL, 'p'},
        {NULL, 0, NULL, 0}
    };

    int opt;
    while ((opt = getopt_long(argc, argv, "i:p:", long_options, NULL)) != -1) {
        switch (opt) {
            case 'i': id = atoi(optarg); break;
            case 'p': tcp_port = atoi(optarg); break;
            default:
                fprintf(stderr, "Usage: %s --id <ID> [--port <TCP_PORT>]\n", argv[0]);
                exit(EXIT_FAILURE);
        }
    }

    if (id <= 0) {
        fprintf(stderr, "L'ID est obligatoire et doit être > 0\n");
        exit(EXIT_FAILURE);
    }

    // Création socket multicast
    int multicast_sock = create_multicast_socket(MULTICAST_GROUP, MULTICAST_PORT);
    if (multicast_sock < 0) {
        fprintf(stderr, "Erreur lors de la création du socket multicast\n");
        exit(EXIT_FAILURE);
    }

    // Création socket TCP
    int tcp_sock = create_tcp_server(&tcp_port);
    if (tcp_sock < 0) {
        fprintf(stderr, "Erreur lors de la création du socket TCP\n");
        exit(EXIT_FAILURE);
    }

    struct in6_addr self_ip;
    char iface_name[IFNAMSIZ];
    if (get_local_ipv6(&self_ip, iface_name) < 0) {
        exit(EXIT_FAILURE);
    }

    char self_ip_str[INET6_ADDRSTRLEN];
    inet_ntop(AF_INET6, &self_ip, self_ip_str, sizeof(self_ip_str));
    printf("Pair ID=%d prêt sur %s:%d\n", id, self_ip_str, tcp_port);

    // Construction du message de JOIN (code 3)
    uint8_t join_msg[1 + 16 + 2] = {3};
    memcpy(join_msg + 1, &self_ip, 16);
    uint16_t port_net = htons(tcp_port);
    memcpy(join_msg + 17, &port_net, 2);

    send_multicast(multicast_sock, join_msg, sizeof(join_msg), MULTICAST_GROUP, MULTICAST_PORT);

    struct pollfd fds[2] = {
        { .fd = multicast_sock, .events = POLLIN },
        { .fd = tcp_sock, .events = POLLIN }
    };

    while (1) {
        int ready = poll(fds, 2, -1);
        if (ready < 0) {
            perror("poll");
            break;
        }

        // Réception multicast
        if (fds[0].revents & POLLIN) {
            uint8_t buffer[BUF_SIZE];
            struct sockaddr_in6 src_addr;
            socklen_t addr_len = sizeof(src_addr);

            ssize_t recv_len = recvfrom(multicast_sock, buffer, BUF_SIZE, 0,
                                        (struct sockaddr*)&src_addr, &addr_len);
            if (recv_len == 19 && buffer[0] == 3) {
                struct in6_addr peer_ip;
                uint16_t peer_port;
                memcpy(&peer_ip, buffer + 1, 16);
                memcpy(&peer_port, buffer + 17, 2);
                peer_port = ntohs(peer_port);

                char ip_str[INET6_ADDRSTRLEN];
                inet_ntop(AF_INET6, &peer_ip, ip_str, sizeof(ip_str));

                // Ignore message from self
                if (memcmp(&peer_ip, &self_ip, sizeof(struct in6_addr)) == 0 && peer_port == tcp_port) {
                    printf("Message JOIN de soi-même ignoré\n");
                    continue;
                }

                // Connexion TCP vers l’émetteur
                int sock = socket(AF_INET6, SOCK_STREAM, 0);
                if (sock < 0) {
                    perror("socket");
                    continue;
                }

                struct sockaddr_in6 dest = {
                    .sin6_family = AF_INET6,
                    .sin6_port = htons(peer_port),
                    .sin6_scope_id = if_nametoindex(iface_name)
                };
                memcpy(&dest.sin6_addr, &peer_ip, 16);

                if (connect(sock, (struct sockaddr*)&dest, sizeof(dest)) < 0) {
                    perror("connect");
                    close(sock);
                    continue;
                }

                uint8_t response[1 + 2 + 16 + 2] = {4};
                uint16_t id_net = htons(id);
                memcpy(response + 1, &id_net, 2);
                memcpy(response + 3, &self_ip, 16);
                memcpy(response + 19, &port_net, 2);

                send(sock, response, sizeof(response), 0);
                close(sock);

                printf("JOIN de %s:%d → réponse envoyée\n", ip_str, peer_port);
            }
        }

        // Connexion entrante TCP
        if (fds[1].revents & POLLIN) {
            struct sockaddr_in6 client_addr;
            socklen_t client_len = sizeof(client_addr);
            int client_sock = accept(tcp_sock, (struct sockaddr*)&client_addr, &client_len);
            if (client_sock >= 0) {
                uint8_t buffer[BUF_SIZE];
                ssize_t recv_len = recv(client_sock, buffer, BUF_SIZE, 0);
                if (recv_len == 21 && buffer[0] == 4) {
                    uint16_t peer_id;
                    struct in6_addr peer_ip;
                    uint16_t peer_port;
                
                    memcpy(&peer_id, buffer + 1, 2);
                    memcpy(&peer_ip, buffer + 3, 16);
                    memcpy(&peer_port, buffer + 19, 2);
                
                    peer_id = ntohs(peer_id);
                    peer_port = ntohs(peer_port);
                
                    char ip_str[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, &peer_ip, ip_str, sizeof(ip_str));
                
                    printf("Réponse JOIN reçue de pair ID=%d à %s:%d\n", peer_id, ip_str, peer_port);
                } else {
                    fprintf(stderr, "Message TCP inattendu ou format incorrect\n");
                }
                close(client_sock);
            }
        }
    }

    close(multicast_sock);
    close(tcp_sock);
    return 0;
}
