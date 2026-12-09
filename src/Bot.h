#pragma once

#include "Jeu.h"

#include <optional>
#include <random>

// Coup de l'IA : rotation et colonne de la boîte de rotation, avant la chute directe
struct CoupIA {
    bool garder = false;
    int rotation = 0;
    int colonne = 0;
};

namespace ia {

// Ce qui distingue les niveaux de l'IA
struct Profil {
    float piecesParSeconde;
    float erreur;  // probabilité de jouer un coup moins bon que le meilleur
    bool garde;    // envisage la pièce gardée
    bool anticipe; // tient compte de la pièce suivante
};
Profil ProfilDe(int niveau);

// Meilleur coup pour la pièce active. nullopt s'il n'y a aucune pose possible.
std::optional<CoupIA> Choisir(const Jeu& jeu, const Profil& profil, std::mt19937& hasard);

} // namespace ia

// Joue une partie comme un joueur : par des actions publiques du Jeu, à cadence fixe
class Bot {
public:
    Bot(int niveau, unsigned graine);

    // À appeler à chaque image, avant jeu.MettreAJour(dt)
    void Jouer(Jeu& jeu, float dt);

private:
    ia::Profil profil;
    std::mt19937 hasard;
    std::optional<CoupIA> coup; // vide : à choisir pour la prochaine pièce
    int numeroPiece = -1;
    float chrono = 0.f;
    float intervalle = 0.f; // entre deux actions

    void Agir(Jeu& jeu);
};
