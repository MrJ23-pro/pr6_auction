#ifndef RETRY_H
#define RETRY_H

#include <netinet/in.h>
#include <time.h>

#define MAX_PENDING_REQ 16
#define MAX_RETRY 3
#define RETRY_TIMEOUT 3 // secondes

// Type de requête à relancer
#define REQ_CODE4 4
#define REQ_CODE7 7
#define REQ_CODE11 11  // Annonce de fin de vente
#define REQ_CODE12 12  // Confirmation de fin de vente

typedef struct {
    int active;
    int code; // 4 ou 7
    struct sockaddr_in6 addr;
    time_t last_sent;
    int retry_count;
    uint32_t local_id;
    uint16_t local_port;
} PendingRequest;

void retry_init();
int retry_add(int code, struct sockaddr_in6 *addr, uint32_t local_id, uint16_t local_port);
void retry_ack(int code, struct sockaddr_in6 *addr);
void retry_tick(int udp_sock);

#endif // RETRY_H
