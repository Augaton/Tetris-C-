#include "Match.h"

#include <cstddef>

namespace {

// Une autre suite de hasard que celle des pièces, à partir de la même graine
constexpr unsigned SEL_TROUS = 0x9e3779b9u;
constexpr unsigned SEL_BOT = 0x7f4a7c15u;

} // namespace

Match::Match(unsigned graine, int niveauIA)
    : adversaire(graine, ParametresPartie{.mode = Mode::Versus, .niveauIA = niveauIA}),
      bot(niveauIA, graine ^ SEL_BOT),
      trous(graine ^ SEL_TROUS) {
    // Le revisionnage montre aussi l'IA : son journal se rejoue comme celui du joueur
    adversaire.ActiverEnregistrement();
}

void Match::Transmettre(const Jeu& source, Jeu& cible) {
    int attaque = 0;
    for (const EvenementJeu& e : source.Evenements())
        if (e.type == EvenementJeu::Type::Lignes) attaque += e.attaque;
    if (attaque > 0) cible.RecevoirDechets(attaque, static_cast<int>(trous() % cst::LARGEUR));
}

void Match::MettreAJour(Jeu& joueur, float dt) {
    Transmettre(joueur, adversaire);
    bot.Jouer(adversaire, dt);
    adversaire.MettreAJour(dt);
    Transmettre(adversaire, joueur);
    adversaire.ViderEvenements();
    if (adversaire.Perdu()) joueur.DeclarerVictoire();
}
