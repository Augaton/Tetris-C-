#include "Son.h"

#include "Ressources.h"

#include <algorithm>
#include <string>

namespace {

struct Description {
    const char* fichier;
    float gain; // égalise des fichiers enregistrés à des niveaux différents
};

constexpr std::array<Description, 11> EFFETS = {{
    {"deplacer.wav", 0.6f}, {"tourner.wav", 0.6f}, {"garder.wav", 0.7f}, {"poser.wav", 0.9f},
    {"lignes.wav", 0.8f},   {"tetris.wav", 0.5f},  {"dechets.wav", 0.8f}, {"palier.wav", 0.5f},
    {"special.wav", 0.5f},  {"victoire.wav", 1.f}, {"defaite.wav", 0.9f},
}};

// Un déplacement maintenu répète le son à chaque case : au plus un toutes les 60 ms
constexpr float DEPLACEMENT_MIN_S = 0.06f;

} // namespace

Son::Son() {
    for (size_t i = 0; i < EFFETS.size(); i++) {
        const auto chemin = ressources::Trouver(std::string("sons/") + EFFETS[i].fichier);
        charges[i] = chemin && tampons[i].loadFromFile(*chemin);
    }
    // sf::Sound exige un tampon dès sa construction : le premier sert de départ
    voix.reserve(VOIX);
    for (size_t i = 0; i < VOIX; i++) voix.emplace_back(tampons[0]);
}

void Son::Jouer(Effet effet, int volume) {
    const auto i = static_cast<size_t>(effet);
    if (volume <= 0 || !charges[i]) return;

    // Tourniquet : une voix libre, sinon la plus ancienne est coupée
    size_t choisie = prochaine;
    for (size_t k = 0; k < VOIX; k++) {
        const size_t candidate = (prochaine + k) % VOIX;
        if (voix[candidate].getStatus() != sf::SoundSource::Status::Playing) {
            choisie = candidate;
            break;
        }
    }
    prochaine = (choisie + 1) % VOIX;

    sf::Sound& son = voix[choisie];
    son.setBuffer(tampons[i]);
    son.setVolume(std::clamp(static_cast<float>(volume), 0.f, 100.f) * EFFETS[i].gain);
    son.play();
}

void Son::Traiter(std::span<const EvenementJeu> evenements, int volume) {
    for (const EvenementJeu& e : evenements) {
        switch (e.type) {
            case EvenementJeu::Type::Deplacement:
                if (dernierDeplacement.getElapsedTime().asSeconds() < DEPLACEMENT_MIN_S) break;
                dernierDeplacement.restart();
                Jouer(Effet::Deplacer, volume);
                break;
            case EvenementJeu::Type::Rotation:     Jouer(Effet::Tourner, volume); break;
            case EvenementJeu::Type::Garde:        Jouer(Effet::Garder, volume); break;
            case EvenementJeu::Type::Verrouillage: Jouer(Effet::Poser, volume); break;
            case EvenementJeu::Type::Lignes:
                if (e.nbLignes >= 4 || (e.nbLignes > 0 && e.tspin != TSpin::Aucun)) Jouer(Effet::Tetris, volume);
                else if (e.nbLignes > 0) Jouer(Effet::Lignes, volume);
                break;
            case EvenementJeu::Type::Niveau:
            case EvenementJeu::Type::Palier:       Jouer(Effet::Palier, volume); break;
            case EvenementJeu::Type::Dechets:      Jouer(Effet::Dechets, volume); break;
            case EvenementJeu::Type::Nettoyage:
            case EvenementJeu::Type::Filet:        Jouer(Effet::Special, volume); break;
            // Le verrouillage qui suit une chute directe porte déjà le son
            case EvenementJeu::Type::ChuteRapide: break;
        }
    }
}
