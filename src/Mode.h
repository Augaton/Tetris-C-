#pragma once

#include <optional>
#include <string_view>

enum class Mode {
    Marathon,  // niveaux croissants jusqu'à la défaite
    Sprint,    // SPRINT_LIGNES lignes le plus vite possible
    Ultra,     // meilleur score en ULTRA_DUREE_S secondes
    Zen,       // sans gravité ni défaite
    Ascension, // paliers de lignes, avec une carte à choisir entre deux paliers
    Versus,    // contre une IA : les lignes effacées lui envoient des déchets
};
inline constexpr int NB_MODES = 6;
inline constexpr int NB_MODES_CLASSES = 5; // Versus, placé en dernier, n'a pas de classement

namespace mode {

inline constexpr int SPRINT_LIGNES = 40;
inline constexpr float ULTRA_DUREE_S = 120.f;
inline constexpr int NIVEAU_DEPART_MAX = 19;
inline constexpr int NIVEAU_IA_MIN = 1;
inline constexpr int NIVEAU_IA_MAX = 5;

} // namespace mode

struct ParametresPartie {
    Mode mode = Mode::Marathon;
    int niveauDepart = 0;                     // Marathon uniquement
    int sprintLignes = mode::SPRINT_LIGNES;   // Sprint uniquement
    int niveauIA = 3;                         // Versus uniquement
};

namespace mode {

// Identifiant utilisé dans les fichiers ("marathon", "sprint"...)
std::string_view Identifiant(Mode m);
std::optional<Mode> DepuisIdentifiant(std::string_view identifiant);

} // namespace mode
