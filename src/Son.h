#pragma once

#include "Jeu.h"

#include <SFML/Audio.hpp>
#include <array>
#include <span>
#include <vector>

// Sons de la partie : fichiers WAV de asset/sons, joués d'après les événements du jeu.
// Sans fichier ou sans périphérique audio, le jeu reste muet, sans erreur.
class Son {
public:
    enum class Effet { Deplacer, Tourner, Garder, Poser, Lignes, Tetris, Dechets, Palier, Special, Victoire, Defaite };

    Son();

    // `volume` : 0 (muet) à 100
    void Traiter(std::span<const EvenementJeu> evenements, int volume);
    void Jouer(Effet effet, int volume);

private:
    static constexpr size_t NB_EFFETS = 11;
    static constexpr size_t VOIX = 8; // sons simultanés

    std::array<sf::SoundBuffer, NB_EFFETS> tampons;
    std::array<bool, NB_EFFETS> charges{};
    std::vector<sf::Sound> voix; // réservé au constructeur
    size_t prochaine = 0;
    sf::Clock dernierDeplacement;
};
