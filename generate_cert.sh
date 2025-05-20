#!/bin/bash

# Créer le répertoire keys s'il n'existe pas
mkdir -p keys

# Générer une clé privée RSA
openssl genrsa -out keys/key.pem 2048

# Générer un certificat auto-signé valide pour 365 jours
openssl req -new -x509 -key keys/key.pem -out keys/certificate.pem -days 365 -subj "/CN=localhost"

# Afficher un message de confirmation
echo "Certificat SSL auto-signé généré avec succès dans le répertoire keys/"
echo "  - Clé privée: keys/key.pem"
echo "  - Certificat: keys/certificate.pem"

# Définir les permissions appropriées
chmod 600 keys/key.pem
chmod 644 keys/certificate.pem
