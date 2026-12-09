#include "Bot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace {

using Grille = Jeu::Grille;

// Colonne laissée vide pour y glisser une barre : quatre lignes d'un coup valent une attaque de 4,
// contre 2 pour un triple. Sans elle, l'IA survit très bien mais n'attaque presque jamais.
constexpr size_t PUITS = cst::LARGEUR - 1;
constexpr int HAUTEUR_PRUDENCE = 11; // au-delà, effacer prime sur préparer une attaque

struct Pose {
    int rotation = 0, colonne = 0;
    double note = -std::numeric_limits<double>::infinity();
};

bool Libre(const Grille& grille, const Cases& forme, int x, int y) {
    for (const Case& c : forme) {
        const int cx = c.x + x, cy = c.y + y;
        if (cx < 0 || cx >= cst::LARGEUR || cy < 0 || cy >= cst::HAUTEUR) return false;
        if (grille[static_cast<size_t>(cy)][static_cast<size_t>(cx)] != 0) return false;
    }
    return true;
}

// Pose la pièce sur la grille et efface les lignes pleines ; renvoie le nombre de lignes effacées
int Appliquer(Grille& grille, const Cases& forme, int x, int y) {
    for (const Case& c : forme) grille[static_cast<size_t>(c.y + y)][static_cast<size_t>(c.x + x)] = 1;
    size_t ecriture = grille.size();
    for (size_t ligne = grille.size(); ligne-- > 0;) {
        if (std::ranges::all_of(grille[ligne], [](int v) { return v != 0; })) continue;
        if (--ecriture != ligne) grille[ecriture] = grille[ligne];
    }
    for (size_t ligne = 0; ligne < ecriture; ligne++) grille[ligne].fill(0);
    return static_cast<int>(ecriture);
}

// Note d'un plateau après une pose : plus elle est haute, mieux c'est
double Noter(const Grille& grille, int effacees) {
    std::array<int, cst::LARGEUR> hauteurs{};
    int trous = 0;
    for (size_t x = 0; x < cst::LARGEUR; x++) {
        bool couvert = false;
        for (size_t y = 0; y < cst::HAUTEUR; y++) {
            if (grille[y][x] != 0) {
                if (!couvert) hauteurs[x] = cst::HAUTEUR - static_cast<int>(y);
                couvert = true;
            } else if (couvert) {
                trous++;
            }
        }
    }

    int somme = 0, bosses = 0;
    for (size_t x = 0; x < PUITS; x++) {
        somme += hauteurs[x];
        if (x + 1 < PUITS) bosses += std::abs(hauteurs[x] - hauteurs[x + 1]);
    }
    const int plusHaute = *std::ranges::max_element(hauteurs);

    double note = -0.5 * somme - 7.0 * trous - 0.4 * bosses;
    // Un bloc dans la zone limite fait perdre : tout le reste passe après
    if (plusHaute > cst::HAUTEUR - cst::LIGNES_ZONE_LIMITE) note -= 10000.0;

    if (plusHaute >= HAUTEUR_PRUDENCE) {
        note += 8.0 * effacees - 1.5 * (plusHaute - HAUTEUR_PRUDENCE);
    } else {
        constexpr std::array<double, 5> LIGNES = {0.0, -5.0, -4.0, -2.0, 40.0};
        note += LIGNES[static_cast<size_t>(std::clamp(effacees, 0, 4))];
        note -= 3.0 * hauteurs[PUITS]; // garder le puits ouvert
    }
    return note;
}

// Appelle `f(rotation, colonne, ligne, forme)` pour chaque pose atteignable en glissant par le haut du plateau.
// Les lignes du haut sont toujours libres entre deux pièces : pas de chemin à chercher.
template <typename F>
void PourChaquePose(const Grille& grille, TypePiece type, F&& f) {
    const int rotations = type == TypePiece::O ? 1 : 4;
    for (int r = 0; r < rotations; r++) {
        const Cases forme = piece::Forme(type, r);
        for (int x = -3; x < cst::LARGEUR; x++) {
            if (!Libre(grille, forme, x, 0)) continue;
            int y = 0;
            while (Libre(grille, forme, x, y + 1)) y++;
            f(r, x, y, forme);
        }
    }
}

double MeilleureNote(const Grille& grille, TypePiece type) {
    double meilleure = -std::numeric_limits<double>::infinity();
    PourChaquePose(grille, type, [&](int, int x, int y, const Cases& forme) {
        Grille essai = grille;
        const int effacees = Appliquer(essai, forme, x, y);
        meilleure = std::max(meilleure, Noter(essai, effacees));
    });
    return meilleure;
}

// Les poses les mieux notées : une IA qui se trompe joue l'une d'elles, pas n'importe quoi
constexpr size_t POSES_GARDEES = 5;
using Classement = std::array<Pose, POSES_GARDEES>;

void Inserer(Classement& classement, const Pose& pose) {
    const auto place = std::ranges::find_if(classement, [&](const Pose& p) { return pose.note > p.note; });
    if (place == classement.end()) return;
    std::shift_right(place, classement.end(), 1);
    *place = pose;
}

Classement Classer(const Grille& grille, TypePiece type, std::optional<TypePiece> suivante) {
    Classement classement{};
    PourChaquePose(grille, type, [&](int r, int x, int y, const Cases& forme) {
        Grille essai = grille;
        const int effacees = Appliquer(essai, forme, x, y);
        double note = Noter(essai, effacees);
        if (suivante) note = 0.3 * note + MeilleureNote(essai, *suivante);
        Inserer(classement, {r, x, note});
    });
    return classement;
}

} // namespace

namespace ia {

Profil ProfilDe(int niveau) {
    constexpr std::array<Profil, mode::NIVEAU_IA_MAX> PROFILS = {{
        {0.5f, 0.30f, false, false},
        {0.8f, 0.18f, false, false},
        {1.1f, 0.08f, true, false},
        {1.5f, 0.03f, true, true},
        {2.0f, 0.00f, true, true},
    }};
    return PROFILS[static_cast<size_t>(std::clamp(niveau, mode::NIVEAU_IA_MIN, mode::NIVEAU_IA_MAX) - 1)];
}

std::optional<CoupIA> Choisir(const Jeu& jeu, const Profil& profil, std::mt19937& hasard) {
    const Grille& grille = jeu.Plateau();
    Classement poses = Classer(grille, jeu.PieceActive(), profil.anticipe ? std::optional(jeu.PieceSuivante()) : std::nullopt);

    // Garder échange la pièce active avec la réserve, ou avec la suivante si la réserve est vide
    bool garder = false;
    if (profil.garde && !jeu.GardeUtilisee()) {
        const TypePiece autre = jeu.PieceGardee().value_or(jeu.PieceSuivante());
        if (autre != jeu.PieceActive()) {
            // Réserve vide : la suivante entre en jeu, celle d'après devient la pièce à anticiper
            const std::optional<TypePiece> apres =
                !profil.anticipe ? std::nullopt : std::optional(jeu.Suivantes()[jeu.PieceGardee() ? 0 : 1]);
            const Classement alternative = Classer(grille, autre, apres);
            if (alternative[0].note > poses[0].note) {
                poses = alternative;
                garder = true;
            }
        }
    }
    if (!std::isfinite(poses[0].note)) return std::nullopt;

    size_t choix = 0;
    if (std::uniform_real_distribution<float>(0.f, 1.f)(hasard) < profil.erreur) {
        const auto valides = static_cast<size_t>(std::ranges::count_if(poses, [](const Pose& p) { return std::isfinite(p.note); }));
        choix = std::uniform_int_distribution<size_t>(0, valides - 1)(hasard);
    }
    return CoupIA{garder, poses[choix].rotation, poses[choix].colonne};
}

} // namespace ia

Bot::Bot(int niveau, unsigned graine) : profil(ia::ProfilDe(niveau)), hasard(graine) {}

void Bot::Agir(Jeu& jeu) {
    if (coup->garder) {
        jeu.Garder();
        coup->garder = false;
        numeroPiece = jeu.NumeroPiece(); // la pièce a changé, le coup choisi est pour celle-ci
        return;
    }
    if (coup->rotation != 0) {
        // Trois quarts de tour horaires = un quart anti-horaire
        const bool horaire = coup->rotation <= 2;
        coup->rotation = horaire ? coup->rotation - 1 : 0;
        if (jeu.Tourner(horaire)) return;
    }
    const int ecart = coup->colonne - jeu.PieceX();
    if (ecart == 0 || !jeu.Deplacer(ecart > 0 ? 1 : -1)) {
        jeu.ChuteRapide();
        coup.reset();
    }
}

void Bot::Jouer(Jeu& jeu, float dt) {
    if (jeu.Fini()) return;

    if (!coup || jeu.NumeroPiece() != numeroPiece) {
        coup = ia::Choisir(jeu, profil, hasard);
        numeroPiece = jeu.NumeroPiece();
        chrono = 0.f;
        // Toutes les actions d'une pièce se répartissent sur le temps qui lui est alloué
        const int actions = 1 + (coup ? (coup->garder ? 1 : 0) + std::min(coup->rotation, 1) + (coup->rotation == 2 ? 1 : 0) +
                                            std::abs(coup->colonne - jeu.PieceX())
                                      : 0);
        intervalle = 1.f / (profil.piecesParSeconde * static_cast<float>(actions));
        if (!coup) {
            jeu.ChuteRapide();
            return;
        }
    }

    chrono += dt;
    while (chrono >= intervalle && coup) {
        chrono -= intervalle;
        Agir(jeu);
    }
}
