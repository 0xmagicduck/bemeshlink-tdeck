# Journal des versions

Le paragraphe d'une version sert de base à ses notes de publication (`release.py --notes`, 2000 octets au
plus). Voir [docs/RELEASES.md](docs/RELEASES.md).

## 0.6.0 (23 décembre 2026)

- Sécurité : code Bluetooth aléatoire par appareil (Réglages › Bluetooth). Il remplace 123456.
- Nouvelle application Merle, l'assistant du réseau.
- Messages : salons, liens meshcore://, Ma position, recherche de contacts, brouillons.
- Nœuds : console d'administration, télémétrie, chemin, nœuds découverts.
- Réseau : fiche répéteur (aussi depuis Nœuds et Carte), répéteurs suivis avec alertes, Ma province,
  préfixe libre.
- Radio : Qui m'entend, voisins, 24 h, test de lien, capture SD, rapport.
- Apparence (couleurs, fond clair), accueil réorganisable à cinq colonnes, raccourcis, assistant de démarrage, écran
  tamisé la nuit.
- Fiabilité : mémoire jamais effacée sans accord, sauvegardes avant extinction, chien de garde, vraie
  extinction, téléchargements qui ne bloquent plus, heure par internet.
- Publication : tests avant signature, étiquette git, promotion de la bêta, intégration continue.

## 0.5.0 (21 décembre 2026)

- Messages : un lien reçu s'ouvre sur le téléphone grâce à un QR code.
- Wardrive : un son à chaque ping, la liste des relais de la session, pas de ping automatique là où la
  session a déjà mesuré, un bilan avec le QR code de la carte de couverture.
- Carte : le trajet du wardrive en direct, coloré selon qui vous a entendu.
- Installation par USB depuis bemeshlink.app/flash.html.

## 0.4.1 (20 décembre 2026)

- Les contacts et les canaux ne peuvent plus être effacés par un redémarrage ou une coupure pendant leur
  enregistrement.

## 0.4.0 (20 décembre 2026)

- Corrige les redémarrages écran éteint.
- Sonneries, relais en direct et musique au démarrage.

## 0.3.0 (20 décembre 2026)

- Messages : épingles, contacts favoris, recherche, copier-coller, accents par appui long.
- Batterie : jauge lissée, autonomie restante, économie automatique, arrêt propre.

## 0.2.0 (20 décembre 2026)

- Première version publiée : nœud MeshCore autonome en français avec Messages, Nœuds, Wardrive, Carte,
  Réseau, Radio, Réglages et mise à jour signée par Wi-Fi.
