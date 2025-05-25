# AuctionP2P - Système d'Enchères Pair-à-Pair

AuctionP2P est un système d'enchères  fonctionnant en mode pair-à-pair (P2P) sur IPv6. Ce système permet aux utilisateurs de créer des enchères, d'enchérir sur des produits et de suivre les enchères en cours, le tout sans serveur central.

## Caractéristiques

- Communication P2P complète via IPv6 multicast et unicast
- Création et supervision d'enchères
- Enchérissement sur des produits
- Détection automatique des pairs
- Mécanisme de ping pour maintenir l'activité des pairs
- Gestion des départs volontaires et involontaires des pairs
- Gestion des timeouts pour les enchères
- Interface en ligne de commande simple

## Prérequis

- Compilateur C (GCC ou Clang)
- Make
- Bibliothèque OpenSSL pour les fonctionnalités cryptographiques

## Installation

1. Clonez le dépôt :
   ```bash
   git clone https://github.com/MrJ23-pro/pr6_auction.git
   cd pr6-auctionp2p-48
   ```

2. Compilez le projet :
   ```bash
   make
   ```

## Utilisation

### Lancement du programme

Pour lancer le programme en mode normal :
```bash
./auctionp2p
```

Pour lancer le programme en mode verbeux (avec plus de logs) :
```bash
./auctionp2p --verbose
```

### Commandes disponibles

Une fois le programme lancé, vous pouvez utiliser les commandes suivantes :

- `JOIN` : Rejoindre le réseau P2P
- `START "<nom_produit>"<prix_initial>` : Créer une nouvelle enchère
- `BID <numero_vente> <prix>` : Enchérir sur une vente existante
- `SHOW` : Afficher les enchères actives
- `QUIT` : Quitter le programme proprement

### Exemple d'utilisation

1. Lancez le programme sur plusieurs terminaux
2. Sur chaque terminal, exécutez la commande `JOIN` pour rejoindre le réseau
3. Sur l'un des terminaux, créez une enchère avec `START "Smartphone" 100`
4. Sur les autres terminaux, vous verrez l'enchère apparaître
5. Enchérissez avec `BID <numero_vente> 150`
6. Utilisez `SHOW` pour voir l'état actuel des enchères

## Fonctionnement du système

### Cycle de vie d'une enchère

1. Un utilisateur crée une enchère avec la commande `START`
2. Les autres utilisateurs peuvent enchérir avec la commande `BID`
3. Si aucune enchère n'est reçue pendant T3_TIMEOUT (15 secondes), le superviseur envoie un message CODE 11 pour annoncer la fin potentielle
4. Après un délai supplémentaire de T3_TIMEOUT, si aucune surenchère n'est reçue, le superviseur envoie un message CODE 12 pour finaliser l'enchère

### Détection d'activité des pairs

- Les pairs envoient régulièrement des pings (CODE 5) pour signaler leur activité
- Si un pair ne répond pas pendant TIMEOUT (30 secondes), il est marqué comme inactif
- Chaque commande locale (START, BID, SHOW) déclenche l'envoi de pings pour maintenir l'activité

### Gestion des départs

- Départ volontaire (QUIT ou Ctrl+C) : Un message CODE 13 est envoyé à tous les pairs
- Départ involontaire (crash) : Les autres pairs détectent l'inactivité et envoient des notifications

## Architecture du code

- `main.c` : Point d'entrée du programme et boucle principale
- `peer.c` : Gestion des pairs et de leur activité
- `auction.c` : Logique des enchères
- `message.c` : Formatage et traitement des messages
- `network.c` : Fonctions réseau de bas niveau
- `protocol.c` : Implémentation du protocole d'enchères

## Dépannage

### Logs

Les logs sont écrits dans les fichiers `log.txt` et `error.txt`. En mode verbeux, des informations supplémentaires sont affichées dans la console.

