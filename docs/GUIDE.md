# Guide de l'utilisateur BeMeshLink (T-Deck Plus)

<!-- Pour compléter ce guide : une application = une section « ## Nom », dans l'ordre du lanceur
     (src/apps/registry.cpp). Dire ce qu'on peut faire, puis les touches. -->

- [Premiers pas](#premiers-pas)
- [Se déplacer](#se-déplacer)
- [Accueil](#accueil)
- [Messages](#messages) · [Nœuds](#nœuds) · [Wardrive](#wardrive) · [Carte](#carte)
- [Réseau](#réseau) · [Radio](#radio) · [Mise à jour](#mise-à-jour) · [Réglages](#réglages)
- [Dépannage](#dépannage)

## Premiers pas

1. Installez le firmware depuis <https://bemeshlink.app/flash.html> (voir le [README](../README.md#installer)).
2. **Réglages › Nœud** : donnez un nom à votre nœud. Les autres le verront.
3. **Réglages › Radio LoRa** : le préréglage belge (869,618 MHz, 62,5 kHz, SF8, CR8) est actif d'origine.
   Changez-le seulement si vos voisins utilisent autre chose.
4. **Réglages › Wi-Fi** : connectez un réseau pour les mises à jour, les cartes, l'état du réseau et
   l'envoi du wardrive. Les messages, eux, n'ont pas besoin d'internet.
5. Envoyez une **annonce** (Nœuds › Ma carte de contact) pour que les autres vous découvrent :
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
réseau** (paquets entendus par minute sur 30 minutes) et les applications. Une pastille indique les
messages non lus, un point jaune une application qui travaille en arrière-plan.

## Messages

- La liste réunit canaux et conversations privées, avec les mentions (`@`) mises en évidence.
- **+** : rejoindre un canal public par son nom (`#brussels`), rejoindre un canal privé avec sa clé, en
  créer un (la clé se partage par QR code) ou écrire à un contact.
- **Loupe** : chercher un canal, un contact ou un mot.
- Ouvrez un message pour répondre, réagir, le copier, mentionner son auteur, lui écrire en privé ou
  afficher le QR code d'un lien, à scanner avec un téléphone.
- Sur vos propres messages, **Entendu par** liste les répéteurs qui les ont relayés.
- Entrée envoie. Un compteur apparaît quand le message approche de la longueur maximale.

## Nœuds

- Onglets *Tous, Favoris, Répéteurs, Salons, Capteurs* ; le tri se change en haut à droite.
- La fiche d'un nœud donne la distance et la direction, la dernière annonce et le chemin connu.
  **Statut** interroge un répéteur, **Tracer** mesure chaque saut aller et retour, **Carte** le situe.
- Les salons demandent un mot de passe.
- Vous pouvez mettre un contact en favori, le partager par QR code ou oublier son chemin (le prochain
  message partira alors en diffusion).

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
- Touches : **+** ou **I** zoom avant, **−** ou **O** zoom arrière, **C** me centrer, **W** trace du
  wardrive, **M** menu, **Q** quitter.

## Réseau

Ce que bemeshlink.app sait du réseau belge (Wi-Fi nécessaire) : le score de santé, les **alertes**,
**Suis-je entendu ?** (vos annonces ont-elles été captées par un observateur), les **répéteurs
proches** et la **portée** estimée là où vous êtes.

## Radio

Pour comprendre ce qui se passe sur les ondes : les paquets reçus en direct et leur chemin, le niveau du
signal et du bruit, un **test de lien** vers un répéteur et l'état du GPS.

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
- **Nœud**, **Affichage** (luminosité, veille), **Sons** (volume, mode nuit, sonneries), **Batterie**
  (économie automatique), **GPS**, **Stockage**, **À propos**.
- **Redémarrer**, **Éteindre** (appuyez sur la boule pour rallumer), **Réinitialisation d'usine**.

**Application MeshCore du téléphone.** Appairez le T-Deck en Bluetooth avec le code affiché dans
Réglages › Bluetooth, et changez ce code : toute personne appairée contrôle votre nœud et peut exporter
sa clé privée.

**Sauvegarder votre identité.** La clé privée du nœud s'exporte depuis l'application MeshCore. Gardez-la
secrète : elle permet de se faire passer pour vous. Une réinitialisation d'usine l'efface.

## Dépannage

| Problème | À essayer |
|---|---|
| Pas de position GPS | Sortez à ciel ouvert ; la première position peut prendre quelques minutes. |
| Personne ne répond | Vérifiez l'antenne et le préréglage radio, puis envoyez une annonce *Partout*. |
| Pas de Wi-Fi | Réseau en 2,4 GHz, mot de passe d'au moins 8 caractères ; nouvel essai chaque minute. |
| Le flash USB échoue | Éteignez, maintenez la boule, rallumez, relâchez, puis relancez l'installation. |
| L'appareil se comporte mal après un autre firmware | Réinstallez depuis le web avec *Erase everything first* (efface tout). |

Une erreur ou une idée : <https://github.com/0xmagicduck/bemeshlink-tdeck/issues>.
