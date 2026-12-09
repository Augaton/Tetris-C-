#pragma once

#include <cstddef>
#include <cstdint>

// Cartes du mode Ascension, à choisir entre deux paliers. Elles durent jusqu'à la fin de la partie.
// Un bonus aide sans contrepartie ; un pacte rapporte des points mais durcit la partie.
enum class Carte : std::uint8_t {
    Frein,         // gravité de 3 niveaux plus lente
    Filet,         // une fois : au lieu de perdre, la moitié haute du plateau est balayée
    DoubleReserve, // deux emplacements de réserve
    SacBeni,       // une barre de plus dans chaque sac
    Sursis,        // délai de verrouillage augmenté de moitié
    Brouillard,    // pacte : seulement 2 pièces visibles dans la file
    SansOmbre,     // pacte : pas de pièce fantôme
    Vertige,       // pacte : plateau affiché à l'envers par moments
    RangeesPiegees, // pacte : une rangée de déchets à intervalles réguliers
    Surregime,     // pacte : gravité de 3 niveaux plus rapide
};
inline constexpr int NB_CARTES = 10;
inline constexpr std::size_t CARTES_PROPOSEES = 3;

namespace carte {

constexpr bool EstPacte(Carte c) {
    return c >= Carte::Brouillard;
}

// Une carte cumulable reste proposée après avoir été prise. Il en existe au moins CARTES_PROPOSEES :
// la pioche n'est jamais vide, quel que soit le nombre de paliers franchis.
constexpr bool Cumulable(Carte c) {
    return c == Carte::Frein || c == Carte::Filet || c == Carte::Surregime;
}

// Points de pourcentage ajoutés au multiplicateur de score
constexpr int BonusScore(Carte c) {
    if (c == Carte::Vertige) return 100;
    return EstPacte(c) ? 50 : 0;
}

} // namespace carte
