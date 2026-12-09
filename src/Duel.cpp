#include "Duel.h"

namespace {

// Une autre suite de hasard que celle des pièces, à partir de la même graine
constexpr unsigned SEL_TROUS = 0x2c1b3c6du;

constexpr ParametresPartie PARAMETRES{.mode = Mode::Versus};

} // namespace

Duel::Duel(unsigned graine) : jeux{Jeu(graine, PARAMETRES), Jeu(graine, PARAMETRES)}, trous(graine ^ SEL_TROUS) {}

void Duel::Transmettre(const Jeu& source, Jeu& cible) {
    int attaque = 0;
    for (const EvenementJeu& e : source.Evenements())
        if (e.type == EvenementJeu::Type::Lignes) attaque += e.attaque;
    if (attaque > 0) cible.RecevoirDechets(attaque, static_cast<int>(trous() % cst::LARGEUR));
}

void Duel::MettreAJour(float dt) {
    if (issue != Issue::EnCours) return;
    for (Jeu& j : jeux) j.MettreAJour(dt);
    Transmettre(jeux[0], jeux[1]);
    Transmettre(jeux[1], jeux[0]);

    const bool perdu1 = jeux[0].Perdu(), perdu2 = jeux[1].Perdu();
    if (perdu1 && perdu2) {
        issue = Issue::Nul; // même image : pas de départage possible
    } else if (perdu1 || perdu2) {
        issue = perdu1 ? Issue::Joueur2 : Issue::Joueur1;
        jeux[perdu1 ? 1 : 0].DeclarerVictoire();
    }
}
