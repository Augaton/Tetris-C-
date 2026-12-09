#pragma once

#include "Jeu.h"
#include "Mode.h"

#include <array>
#include <filesystem>
#include <string>

// Totaux de toutes les parties jouées dans un mode
struct BilanMode {
    long long parties = 0;
    long long lignes = 0;
    long long pieces = 0;
    long long tempsMs = 0;
    long long tetris = 0; // effacements de quatre lignes
    int comboMax = 0;
};

// Résultats contre l'IA d'un niveau
struct BilanVersus {
    int victoires = 0;
    int defaites = 0;
    int serie = 0;         // victoires d'affilée en cours
    int meilleureSerie = 0;
};

// Ce que le joueur a accompli en tout, gardé d'une session à l'autre. Les compteurs se bloquent à LIMITE
// plutôt que de déborder, quel que soit le fichier lu.
class Bilans {
public:
    static constexpr long long LIMITE = 1'000'000'000'000LL;

    // Ajoute une partie terminée (ou quittée) : elle compte dès qu'une pièce a été posée
    void AjouterPartie(Mode mode, const Statistiques& stats, int lignes, float secondes);
    // Versus : une partie menée à son terme contre l'IA de ce niveau
    void AjouterVersus(int niveauIA, bool victoire);

    const BilanMode& Du(Mode mode) const { return modes[static_cast<size_t>(mode)]; }
    const BilanVersus& Versus(int niveauIA) const;

    std::string Serialiser() const;
    // Lignes invalides ignorées
    static Bilans Analyser(const std::string& contenu);

private:
    std::array<BilanMode, NB_MODES> modes;
    std::array<BilanVersus, mode::NIVEAU_IA_MAX> versus;
};

namespace bilans {

std::filesystem::path CheminFichier();
Bilans Charger(const std::filesystem::path& chemin);
bool Sauvegarder(const std::filesystem::path& chemin, const Bilans& bilans);

} // namespace bilans
