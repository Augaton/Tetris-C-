#pragma once

// Constantes du jeu. Aucune dépendance à SFML pour que la logique reste testable.
namespace cst {

struct Point {
    float x, y;
};

// Plateau
inline constexpr int LARGEUR = 10;
inline constexpr int HAUTEUR = 20;
inline constexpr int LIGNES_ZONE_LIMITE = 4; // lignes au-dessus de la ligne rouge

// Zone de jeu en coordonnées logiques : la vue s'élargit pour remplir la fenêtre
inline constexpr unsigned FENETRE_LARGEUR = 900;
inline constexpr unsigned FENETRE_HAUTEUR = 540;

// Côté d'une case du plateau à l'écran (unités logiques)
inline constexpr int TUILE = 22;

// Coin haut-gauche de la grille : le plateau est centré dans la zone logique
inline constexpr Point PLATEAU = {(FENETRE_LARGEUR - TUILE * LARGEUR) / 2.f, (FENETRE_HAUTEUR - TUILE * HAUTEUR) / 2.f};

// Progression
inline constexpr int LIGNES_PAR_NIVEAU = 10;
inline constexpr int NIVEAU_MAX = 29;

// Gravité du standard : (GRAVITE_BASE - GRAVITE_PENTE * niveau)^niveau secondes par ligne,
// soit 1 s au niveau 0, 0,04 s au niveau 10 et la chute quasi instantanée (« 20G ») vers le niveau 19
inline constexpr float GRAVITE_BASE = 0.8f;
inline constexpr float GRAVITE_PENTE = 0.007f;

// Déchets : tuile grise, jamais une pièce ; au plus DECHETS_PAR_POSE lignes montent à chaque verrouillage
inline constexpr int TUILE_DECHET = 8;
inline constexpr int DECHETS_MAX = 20; // en attente
inline constexpr int DECHETS_PAR_POSE = 8;

// Ascension : objectif du palier p = LIGNES_PALIER_BASE + p lignes ; le niveau suit le palier
inline constexpr int LIGNES_PALIER_BASE = 5;
inline constexpr int DECALAGE_GRAVITE_CARTE = 3;  // niveaux gagnés ou perdus par Frein et Surrégime
inline constexpr float BONUS_SURSIS = 1.5f;       // délai de verrouillage multiplié
inline constexpr int SUIVANTES_BROUILLARD = 2;    // pièces visibles dans la file
inline constexpr float RANGEE_PIEGEE_S = 25.f;    // une rangée de déchets à cet intervalle
inline constexpr float VERTIGE_PERIODE_S = 40.f;  // un cycle complet
inline constexpr float VERTIGE_DUREE_S = 10.f;    // dont ce temps à l'envers, à la fin du cycle
inline constexpr float VERTIGE_BASCULE_S = 0.35f; // durée du retournement

inline constexpr float COMBO_DUREE_S = 4.f;
inline constexpr float COMBO_DISPARITION_S = 0.25f; // fondu du badge quand le combo est perdu

// Écran de reprise après une pause
inline constexpr float COMPTE_A_REBOURS_S = 0.6f; // durée de chaque chiffre (3, 2, 1)

} // namespace cst
