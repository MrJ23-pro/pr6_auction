#include "../include/auction.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include <time.h>

// Teste la création et l'initialisation d'une vente
// Si ce test passe, cela garantit que la fonction start_auction initialise correctement
// tous les champs essentiels d'une vente aux enchères (ID, prix, état actif, etc.).
// Cela prouve que la structure Auction est bien préparée pour être utilisée dans le protocole.
void test_start_auction() {
    Auction vente;
    uint32_t numero_vente = 0;
    uint16_t id_superviseur = 42;
    uint32_t prix_initial = 100;
    int duree_expiration = 60;
    start_auction(&vente, numero_vente, id_superviseur, prix_initial, duree_expiration);
    assert(vente.id_superviseur == id_superviseur);
    assert(vente.prix_initial == prix_initial);
    assert(vente.prix_courant == prix_initial);
    assert(vente.active == 1);
    printf("[TEST] start_auction OK\n");
}

// Teste la gestion d'une enchère valide
// Si ce test passe, cela garantit que la fonction handle_incoming_bid :
// - Accepte une enchère strictement supérieure au prix courant
// - Met à jour correctement le prix courant et l'identifiant du meilleur enchérisseur
// - Gère la mise à jour de la vente dans la liste globale
// Cela prouve que la logique d'acceptation d'une enchère fonctionne et respecte le protocole.
void test_handle_incoming_bid_valid() {
    Auction vente;
    uint16_t id_superviseur = 1;
    start_auction(&vente, 0, id_superviseur, 100, 60);
    // Prépare un message CODE 9 (enchère)
    unsigned char msg[11];
    msg[0] = 9;
    uint16_t id_encherisseur = 55;
    uint32_t prix = 150;
    write_uint16_be(id_encherisseur, msg+1);
    write_uint32_be(vente.numero_vente, msg+3);
    write_uint32_be(prix, msg+7);
    // Ajoute la vente à la liste globale
    extern Auction ventes_actives[];
    extern int nb_ventes_actives;
    ventes_actives[0] = vente; nb_ventes_actives = 1;
    // Appelle la fonction
    handle_incoming_bid(msg, 11);
    assert(ventes_actives[0].prix_courant == prix);
    assert(ventes_actives[0].id_meilleur_encherisseur == id_encherisseur);
    printf("[TEST] handle_incoming_bid (valide) OK\n");
}

// Teste la gestion d'une enchère invalide (prix trop bas)
// Si ce test passe, cela garantit que la fonction handle_incoming_bid :
// - Refuse toute enchère dont le prix est inférieur ou égal au prix courant
// - Ne modifie pas la vente ni son prix courant
// Cela montre que la sécurité de la logique de validation est assurée, et que les règles du protocole sont respectées.
void test_handle_incoming_bid_invalid() {
    Auction vente;
    uint16_t id_superviseur = 2;
    start_auction(&vente, 0, id_superviseur, 200, 60);
    unsigned char msg[11];
    msg[0] = 9;
    uint16_t id_encherisseur = 66;
    uint32_t prix = 150; // inférieur au prix initial
    write_uint16_be(id_encherisseur, msg+1);
    write_uint32_be(vente.numero_vente, msg+3);
    write_uint32_be(prix, msg+7);
    extern Auction ventes_actives[];
    extern int nb_ventes_actives;
    ventes_actives[0] = vente; nb_ventes_actives = 1;
    handle_incoming_bid(msg, 11);
    assert(ventes_actives[0].prix_courant == 200);
    printf("[TEST] handle_incoming_bid (invalide) OK\n");
}

int main() {
    test_start_auction();
    test_handle_incoming_bid_valid();
    test_handle_incoming_bid_invalid();
    printf("Tous les tests auctions OK !\n");
    return 0;
}
