#pragma once

#include "Jeu.h"

#include <array>
#include <random>

// Duel local : deux joueurs humains, deux plateaux qui reçoivent les mêmes pièces, et les déchets qui
// passent de l'un à l'autre. Pas de journal : un duel n'est ni classé ni revu.
class Duel {
public:
    enum class Issue { EnCours, Joueur1, Joueur2, Nul };

    explicit Duel(unsigned graine);

    Jeu& Joueur(size_t i) { return jeux[i]; }
    const Jeu& Joueur(size_t i) const { return jeux[i]; }

    // Fait avancer les deux parties et échange les attaques de cette image. Les actions des joueurs
    // sont appliquées avant ; à appeler avant `ViderEvenements` des deux jeux.
    void MettreAJour(float dt);

    Issue Resultat() const { return issue; }

private:
    std::array<Jeu, 2> jeux;
    std::mt19937 trous;
    Issue issue = Issue::EnCours;

    void Transmettre(const Jeu& source, Jeu& cible);
};
