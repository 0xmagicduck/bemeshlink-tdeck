# Guide de l'utilisateur BeMeshLink (T-Deck Plus)

<!-- Pour compléter ce guide : une application = une section « ## Nom », dans l'ordre du lanceur
     (src/apps/registry.cpp). Dire ce qu'on peut faire, puis les touches. -->

- [Premiers pas](#premiers-pas)
- [Se déplacer](#se-déplacer)
- [Accueil](#accueil)
- [Messages](#messages) · [Nœuds](#nœuds) · [Wardrive](#wardrive) · [Carte](#carte)
- [Réseau](#réseau) · [Merle](#merle) · [Radio](#radio) · [Mise à jour](#mise-à-jour) · [Réglages](#réglages)
- [Dépannage](#dépannage)

## Premiers pas

1. Installez le firmware depuis <https://bemeshlink.app/flash.html> (voir le [README](../README.md#installer)).
2. Au premier démarrage, un **assistant** s'ouvre tant que le nœud porte son nom d'usine : nom, réglage
   radio, position, Wi-Fi. Vous pouvez le passer, et le relancer depuis **Réglages › Assistant de
   démarrage**.
3. **Nom** : les autres le verront.
4. **Radio** : le préréglage belge (869,618 MHz, 62,5 kHz, SF8, CR8) est actif d'origine. Changez-le
   seulement si vos voisins utilisent autre chose.
5. **Wi-Fi** : il sert aux mises à jour, aux cartes, à l'état du réseau, à Merle et à l'envoi du
   wardrive, et met l'horloge à l'heure. Les messages, eux, n'ont pas besoin d'internet.
6. Envoyez une **annonce** (Nœuds › Ma carte de contact) pour que les autres vous découvrent :
   *Autour* pour les voisins directs, *Partout* pour tout le réseau.

L'antenne LoRa doit être vissée avant d'allumer l'appareil.

## Se déplacer

| Geste | Effet |
|---|---|
| Boule haut / bas | élément précédent / suivant (le jaune montre où vous êtes) |
| Clic de la boule, ou Entrée | ouvrir, valider, envoyer |
| Boule à gauche | retour (dans un champ de texte, elle déplace le curseur) |
| Toucher l'écran | tout est aussi tactile ; le chevron en haut à gauche revient en arrière |
| Lettre maintenue | variantes accentuées (é, è, ç…) |
| Alt+C / Alt+V | copier / coller dans un champ de texte |

Les appuis longs et les raccourcis Alt demandent un clavier T-Deck au micrologiciel de juin 2025 ou
plus récent.

La **barre d'état** montre l'heure, les messages non lus, le Bluetooth, le Wi-Fi, le GPS, la batterie,
et `WD` suivi du nombre de pings pendant un wardrive. L'écran s'éteint après un moment d'inactivité ;
le nœud continue de recevoir. Une touche ou la boule le rallume.

## Accueil

L'heure et la date, le nom de votre nœud, le nombre de nœuds actifs depuis une heure, le **pouls du
réseau** (paquets entendus par minute sur 30 minutes) et les applications ; la liste défile. Une pastille
indique les messages non lus, un point jaune une application qui travaille en arrière-plan.

- Une lettre ouvre directement une application : **M** Messages, **N** Nœuds, **W** Wardrive, **C**
  Carte, **R** Réseau, **E** Merle, **L** Radio, **U** Mise à jour, **S** Réglages.
- **Espace**, ou un appui sur l'heure : actions rapides (envoyer une annonce, couper le son, luminosité,
  Wi-Fi, éteindre l'écran).
- **Réglages › Accueil** : choisir, ordonner et masquer les applications, et remplacer le pouls par le
  **score du réseau** (celui que l'application Réseau a chargé dans les 12 dernières heures).

## Messages

- La liste réunit canaux et conversations privées, avec les mentions (`@`) mises en évidence.
- **+** : rejoindre un canal public par son nom (`#brussels`), rejoindre un canal privé avec sa clé, en
  créer un (la clé se partage par QR code) ou écrire à un contact, avec recherche par nom.
- **Liens `meshcore://`** : un lien de canal ou de contact reçu dans un message, collé dans le formulaire
  ou copié s'ouvre et s'ajoute sur l'appareil.
- **Loupe** : chercher un canal, un contact ou un mot.
- Ouvrez un message pour répondre, réagir, le copier, mentionner son auteur, lui écrire en privé ou
  afficher le QR code d'un lien, à scanner avec un téléphone.
- Insérez **Ma position** dans un message ; des coordonnées reçues s'ouvrent avec **Voir sur la carte**.
- Dans un **salon** (room server), chaque message porte le nom de son auteur.
- Sur vos propres messages, **Entendu par** liste les répéteurs qui les ont relayés.
- Entrée envoie. Un compteur apparaît quand le message approche de la longueur maximale. Un texte non
  envoyé reste en *Brouillon* jusqu'au redémarrage.

## Nœuds

- Onglets *Tous, Favoris, Répéteurs, Salons, Capteurs* ; le tri se change en haut à droite.
- La fiche d'un nœud donne la distance et la direction, la dernière annonce et le chemin connu.
  **Statut** interroge un répéteur, **Tracer** mesure chaque saut aller et retour, **Carte** le situe.
- **Chemin** nomme les sauts, permet de découvrir un chemin ou de l'oublier (le prochain message partira
  alors en diffusion). **Mesures** demande la télémétrie (tension, température…).
- Les salons demandent un mot de passe ; **Écrire** y ouvre la conversation.
- Après une connexion en **administrateur** à un répéteur ou un salon, la **console** envoie des
  commandes (le redémarrage demande une confirmation).
- **Découverts** : les nœuds entendus mais pas enregistrés (ajout automatique désactivé, ou carnet
  plein) ; **Ajouter** les garde.
- Vous pouvez mettre un contact en favori ou le partager par QR code.
- Sur un répéteur, **Fiche sur bemeshlink.app** ouvre sa fiche réseau et **Demander à Merle** pose une
  question à son sujet.

## Wardrive

Le T-Deck envoie un court ping, note les répéteurs qui l'ont entendu et alimente la carte de couverture
de <https://bemeshlink.app/#wardrive>.

1. Placez-vous à ciel ouvert et attendez la position GPS.
2. **Démarrer**. Un ping part tous les 150 m (réglable), et au plus tôt 30 s après le précédent.
3. Chaque ping sonne : une note montante par répéteur qui vous entend, une note grave si personne.
4. **Arrêter** affiche le bilan et un QR code vers la carte.

Touches, depuis l'écran principal du wardrive : **Espace** ou **P** ping manuel, **R** répéteurs de la
session, **M** le trajet sur la carte. La session continue si vous changez d'application.

**Vie privée.** Le ping radio ne contient pas votre position, mais les mesures envoyées à
bemeshlink.app contiennent les positions et un identifiant tiré de votre clé publique. Dans les réglages
du wardrive, enregistrez votre domicile et un rayon : rien n'est envoyé à l'intérieur. Sans Wi-Fi, les
mesures attendent sur l'appareil.

## Carte

- Avec une carte SD (FAT32), téléchargez des zones pour les consulter sans réseau : menu **Cartes hors
  ligne**, en Wi-Fi. Sans carte SD, la carte s'affiche seulement en ligne.
- La boule déplace la carte, un clic ouvre le menu (calques, répéteurs, trace du wardrive).
- Sur un répéteur de bemeshlink.app, **Fiche** ouvre son état et son historique.
- Touches : **+** ou **I** zoom avant, **−** ou **O** zoom arrière, **C** me centrer, **W** trace du
  wardrive, **M** menu, **Q** quitter.

## Réseau

Ce que bemeshlink.app sait du réseau belge (Wi-Fi nécessaire) : le score de santé, le nombre de
répéteurs suivis en service, les **alertes**, **Suis-je entendu ?** (vos annonces ont-elles été captées
par un observateur), les **répéteurs proches** et la **portée** estimée là où vous êtes.

- La **fiche d'un répéteur** : état, 168 dernières heures, disponibilité sur 7 et 30 jours, voisins,
  carte, réglages **#BEmesh**, QR code, partage dans un canal, question à Merle.
- **Mes répéteurs** : suivez-en jusqu'à 8 ; une alerte sonne quand l'un tombe ou revient (vérifié toutes
  les 15 minutes, pas en mode économie).
- **Ma province** : pannes en cours, goulots d'étranglement et charge du canal.
- **Préfixe libre** : un préfixe disponible pour installer un nouveau répéteur.

*Portée ici* et *Préfixe libre* envoient votre position, à 10 m près, à bemeshlink.app.

## Merle

L'assistant du site, qui répond sur l'état du réseau (Wi-Fi nécessaire). Choisissez une question proposée
ou tapez la vôtre ; la réponse s'affiche au fur et à mesure et **Arrêter** l'interrompt. Le menu à droite
de la saisie ouvre les sources en QR code et la fiche des répéteurs cités, retire le contexte ou efface la
conversation, qui n'est pas gardée après un redémarrage.

**Vie privée.** Merle est une IA. Vos questions et les derniers échanges sont envoyés à bemeshlink.app,
qui les transmet à Anthropic avec des données publiques du réseau, plus la province ou le répéteur affiché
en haut de l'écran. N'écrivez pas de données personnelles.

## Radio

Pour comprendre ce qui se passe sur les ondes :

- **Qui m'entend** : une requête à un saut ; chaque répéteur proche répond avec le signal qu'il a mesuré
  (au plus une fois toutes les 30 s).
- **Paquets** reçus en direct et leur chemin, **Signal** et bruit des 10 dernières minutes.
- **Voisins** les plus entendus, et **Canal 24 h** (charge, bruit, niveau du signal).
- **Test de lien** : jusqu'à 20 demandes d'état à un répéteur, avec le taux de réponse et le signal dans
  les deux sens. Le mot de passe n'est demandé que si la connexion sans mot de passe échoue.
- **Capture sur carte SD** : les paquets reçus dans `/captures/`, en CSV (20 Mo par jour au plus).
- **Rapport** de terrain : à enregistrer sur la carte SD, à résumer dans un canal ou à ouvrir sur
  bemeshlink.app par QR code.
- **GPS** : position, satellites et heure.

L'historique de 24 h, les voisins et le dernier scan sont effacés au redémarrage.

## Mise à jour

L'appareil vérifie les nouveautés au démarrage puis toutes les 6 heures. Une pastille signale une
nouvelle version ; rien ne s'installe sans votre accord.

- Il faut le Wi-Fi et au moins 30 % de batterie, ou l'USB.
- Vous pouvez quitter l'écran ou annuler pendant le téléchargement.
- Après l'installation, redémarrez quand vous voulez. Si la nouvelle version ne démarre pas trois fois de
  suite, l'ancienne revient toute seule.
- Le canal **bêta** reçoit les versions en avance, moins éprouvées.

## Réglages

- **Wi-Fi**, **Bluetooth**, **Radio LoRa**.
- **Nœud**, **Affichage** (luminosité, veille, *Écran tamisé la nuit* aux heures réglées dans Sons : la luminosité reste alors à 3/16 au plus),
  **Sons** (volume, mode nuit, sonneries).
- **Apparence** : 7 couleurs et 4 fonds, dont *Plein soleil* (clair) et *Contraste élevé*. La carte reste
  sombre.
- **Accueil**, **Batterie** (économie automatique), **GPS**, **Stockage**, **À propos**.
- **Assistant de démarrage**, **Redémarrer**, **Éteindre** (tout est coupé ; appuyez sur la boule pour
  rallumer), **Réinitialisation d'usine**.

**Application MeshCore du téléphone.** Appairez le T-Deck en Bluetooth avec le code affiché dans
**Réglages › Bluetooth**. Chaque appareil tire son propre code à six chiffres ; un T-Deck qui utilisait
encore `123456` en reçoit un nouveau avec cette version, à saisir au prochain appairage. Gardez-le pour
vous : toute personne appairée contrôle votre nœud et peut exporter sa clé privée.

**Sauvegarder votre identité.** La clé privée du nœud s'exporte depuis l'application MeshCore. Gardez-la
secrète : elle permet de se faire passer pour vous. Une réinitialisation d'usine l'efface.

## Dépannage

| Problème | À essayer |
|---|---|
| Pas de position GPS | Sortez à ciel ouvert ; la première position peut prendre quelques minutes. |
| Personne ne répond | Vérifiez l'antenne et le préréglage radio, puis envoyez une annonce *Partout*. |
| « Mémoire illisible » au démarrage | Éteignez et rallumez. En dernier recours, maintenez la boule 5 s : **tout est effacé**. |
| Pas de Wi-Fi | Réseau en 2,4 GHz, mot de passe d'au moins 8 caractères ; nouvel essai chaque minute. |
| Le flash USB échoue | Éteignez, maintenez la boule, rallumez, relâchez, puis relancez l'installation. |
| L'appareil se comporte mal après un autre firmware | Réinstallez depuis le web avec *Erase everything first* (efface tout). |

Une erreur ou une idée : <https://github.com/0xmagicduck/bemeshlink-tdeck/issues>.
