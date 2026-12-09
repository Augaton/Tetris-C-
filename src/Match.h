#pragma once

#include "Bot.h"
#include "Jeu.h"

#include <random>

// Versus : l'IA, sa partie, et les déchets qui passent d'un plateau à l'autre.
// Les deux plateaux reçoivent les mêmes pièces.
class Match {
public:
    Match(unsigned graine, int niveauIA);

    // Fait jouer l'IA et échange les attaques de cette image. À appeler avant joueur.ViderEvenements().
    void MettreAJour(Jeu& joueur, float dt);

    const Jeu& Adversaire() const { return adversaire; }
    const Enregistrement& JournalAdversaire() const { return adversaire.Journal(); }
    int NiveauIA() const { return adversaire.Parametres().niveauIA; }

private:
    Jeu adversaire;
    Bot bot;
    std::mt19937 trous;

    void Transmettre(const Jeu& source, Jeu& cible);
};
