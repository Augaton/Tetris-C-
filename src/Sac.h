#pragma once

#include "Piece.h"

#include <random>
#include <vector>

// Tirage « 7-bag » : les 7 pièces sortent dans un ordre mélangé avant de se répéter
class Sac {
public:
    explicit Sac(unsigned graine);
    TypePiece Tirer();

    // Une barre (I) de plus dans chaque sac à venir
    void AjouterBarre() { barresEnPlus++; }

    // Entier de 0 à borne - 1, pour le hasard des règles (cartes, trous des déchets). Générateur à part :
    // l'ordre des pièces n'en dépend pas.
    unsigned Hasard(unsigned borne);

private:
    std::mt19937 rng;
    std::mt19937 rngRegles;
    std::vector<TypePiece> pieces;
    int barresEnPlus = 0;
};
