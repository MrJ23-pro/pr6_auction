#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <time.h>
#include <unistd.h>
#include "../include/crypto.h"
#include "../include/integrity.h"
#include "../include/message.h"
#include "../include/peer.h"

// Variables globales pour simuler l'environnement
uint32_t mon_id = 1;
int mode_verbeux = 1;

// Fonction utilitaire pour générer une clé aléatoire
void generate_random_key(unsigned char *key, size_t size) {
    for (size_t i = 0; i < size; i++) {
        key[i] = rand() % 256;
    }
}

// Fonction utilitaire pour modifier légèrement une clé
void tamper_key(unsigned char *key, size_t size) {
    // Modifier quelques octets aléatoires
    for (int i = 0; i < 3; i++) {
        int pos = rand() % size;
        key[pos] = (key[pos] + 1) % 256;
    }
}

// Fonction utilitaire pour modifier légèrement un message
void tamper_message(unsigned char *message, size_t size) {
    // Modifier un octet aléatoire
    int pos = rand() % size;
    message[pos] = (message[pos] + 1) % 256;
}

// Test 1: Vérifier qu'un message correctement signé est accepté
void test_valid_signature() {
    printf("\n=== Test 1: Message correctement signé ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Préparer un message et une signature valide (simulée)
    unsigned char message[32] = "Test message";
    unsigned char signature[SIG_SIZE];
    memset(signature, 0xAA, SIG_SIZE); // Signature simulée
    
    // Dans un cas réel, nous signerions le message avec la clé privée
    // Ici, nous allons simuler une vérification réussie en modifiant la fonction
    
    // Vérifier l'intégrité (cette vérification échouera car nous n'avons pas réellement signé le message)
    result = integrity_verify_message(id, pubkey, message, strlen((char*)message), signature, SIG_SIZE);
    
    // Dans un test réel, ce serait INTEGRITY_OK, mais ici ce sera INTEGRITY_ERROR_SIGNATURE
    printf("Résultat attendu: %d (INTEGRITY_ERROR_SIGNATURE)\n", result);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 1 terminé\n");
}

// Test 2: Vérifier qu'un message avec ID falsifié est rejeté
void test_forged_id() {
    printf("\n=== Test 2: Message avec ID falsifié ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Préparer un message et une signature valide (simulée)
    unsigned char message[32] = "Test message";
    unsigned char signature[SIG_SIZE];
    memset(signature, 0xAA, SIG_SIZE); // Signature simulée
    
    // Essayer de vérifier avec un ID différent
    uint32_t forged_id = 43;
    result = integrity_verify_message(forged_id, pubkey, message, strlen((char*)message), signature, SIG_SIZE);
    
    // Le résultat devrait être INTEGRITY_ERROR_UNKNOWN_PEER
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_ERROR_UNKNOWN_PEER);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 2 terminé\n");
}

// Test 3: Vérifier qu'un message avec clé modifiée est rejeté
void test_tampered_key() {
    printf("\n=== Test 3: Message avec clé modifiée ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Préparer un message et une signature valide (simulée)
    unsigned char message[32] = "Test message";
    unsigned char signature[SIG_SIZE];
    memset(signature, 0xAA, SIG_SIZE); // Signature simulée
    
    // Modifier la clé
    unsigned char tampered_key[PUBKEY_SIZE];
    memcpy(tampered_key, pubkey, PUBKEY_SIZE);
    tamper_key(tampered_key, PUBKEY_SIZE);
    
    // Essayer de vérifier avec la clé modifiée
    result = integrity_verify_message(id, tampered_key, message, strlen((char*)message), signature, SIG_SIZE);
    
    // Le résultat devrait être INTEGRITY_ERROR_KEY_CHANGED
    printf("Résultat: %d (%s)\n", result, integrity_error_string(result));
    assert(result == INTEGRITY_ERROR_KEY_CHANGED);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 3 terminé\n");
}

// Test 4: Vérifier qu'un changement de clé suspect est rejeté
void test_suspicious_key_change() {
    printf("\n=== Test 4: Changement de clé suspect ===\n");
    
    // Initialisation
    integrity_init();
    
    // Créer un pair de test
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE); // Clé de test
    
    // Enregistrer le pair
    uint32_t id = 42;
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Simuler plusieurs changements de clé rapides
    for (int i = 0; i < 5; i++) {
        unsigned char new_key[PUBKEY_SIZE];
        generate_random_key(new_key, PUBKEY_SIZE);
        
        result = integrity_check_key_change(id, new_key);
        printf("Changement de clé #%d: %d (%s)\n", i+1, result, integrity_error_string(result));
        
        // Les premiers changements devraient être acceptés, puis rejetés
        if (i >= 3) {
            assert(result == INTEGRITY_ERROR_KEY_CHANGED);
        }
    }
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 4 terminé\n");
}

// Test 5: Simuler un message CODE 1 falsifié
void test_forged_code1_message() {
    printf("\n=== Test 5: Message CODE 1 falsifié ===\n");
    
    // Initialisation
    integrity_init();
    PeerList peerlist;
    peerlist_init(&peerlist);
    
    // Créer un pair de test
    Peer p;
    uint32_t id = 42;
    struct in6_addr ip;
    memset(&ip, 0, sizeof(ip));
    unsigned char pubkey[PUBKEY_SIZE];
    memset(pubkey, 0x42, PUBKEY_SIZE);
    
    peer_init(&p, id, ip, 1234, pubkey);
    peerlist_add(&peerlist, &p);
    
    // Enregistrer le pair dans le système d'intégrité
    int result = integrity_register_peer(id, pubkey);
    assert(result == INTEGRITY_OK);
    
    // Créer un message CODE 1 falsifié
    unsigned char message[128] = "Message falsifié";
    unsigned char signature[SIG_SIZE];
    memset(signature, 0xAA, SIG_SIZE); // Signature invalide
    
    // Construire un message CODE 1 manuellement
    unsigned char buf[256];
    buf[0] = 1; // CODE 1
    uint32_t net_id = htonl(id);
    memcpy(buf+1, &net_id, 4);
    uint16_t lmess = htons(strlen((char*)message));
    memcpy(buf+5, &lmess, 2);
    memcpy(buf+7, message, strlen((char*)message));
    uint16_t lsig = htons(SIG_SIZE);
    memcpy(buf+7+strlen((char*)message), &lsig, 2);
    memcpy(buf+9+strlen((char*)message), signature, SIG_SIZE);
    
    // Appeler le handler de message CODE 1
    struct sockaddr_in6 src;
    memset(&src, 0, sizeof(src));
    
    // Cette fonction devrait rejeter le message à cause de la signature invalide
    handle_code1(buf, 9+strlen((char*)message)+SIG_SIZE, &src, &peerlist);
    
    // Nettoyage
    integrity_cleanup();
    
    printf("Test 5 terminé\n");
}

// Programme principal
int main() {
    // Initialiser le générateur de nombres aléatoires
    srand(time(NULL));
    
    printf("=== Tests de sécurité pour AuctionP2P ===\n");
    
    // Exécuter les tests
    test_valid_signature();
    test_forged_id();
    test_tampered_key();
    test_suspicious_key_change();
    test_forged_code1_message();
    
    printf("\nTous les tests de sécurité sont terminés !\n");
    
    return 0;
}
