# Journal des versions

Le paragraphe d'une version sert de base à ses notes de publication (`release.py --notes`, 2000 octets au
plus). Voir [docs/RELEASES.md](docs/RELEASES.md).

## Non publié

- Publication : tests obligatoires avant la signature, étiquette git `vX.Y.Z`, promotion de la bêta vers
  la version stable sans recompiler, refus des fichiers non suivis.
- Compilation reproductible : toutes les bibliothèques sont fixées à une version exacte.
- Intégration continue : tests, compilation, budget de taille et captures du simulateur.
- Documentation : README, guide de l'utilisateur, composants tiers, liste de publication.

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
