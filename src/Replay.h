#pragma once

#include "Classements.h"
#include "Jeu.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Meilleure partie d'un mode, gardée sur disque : revisionnage et fantôme de course
struct PartieEnregistree {
    Enregistrement journal;
    EntreeClassement resultat;      // la date n'est pas enregistrée
    std::vector<float> tempsLignes; // [n] : temps de jeu à la (n + 1)e ligne effacée
};

namespace replay {

std::filesystem::path CheminFichier(Mode mode);

std::string Serialiser(const Enregistrement& journal, const EntreeClassement& resultat);

// Rejette un fichier tronqué ou modifié : chaque commande est validée, puis la partie est rejouée et doit
// retrouver son résultat. Une partie jouée avec d'anciennes règles s'arrête donc là, sans gêner personne.
std::optional<PartieEnregistree> Analyser(std::string_view contenu);

std::optional<PartieEnregistree> Charger(const std::filesystem::path& chemin);

// Garde la partie si aucune n'est enregistrée pour ce mode, ou si elle est meilleure que celle qui l'est.
// Renvoie false si l'écriture échoue.
bool Conserver(const std::filesystem::path& chemin, const Enregistrement& journal, const EntreeClassement& resultat);

} // namespace replay

// Partie enregistrée rejouée en même temps que celle du joueur
class Fantome {
public:
    explicit Fantome(PartieEnregistree enregistree);

    // Rejoue jusqu'au temps de jeu `tempsCible`
    void Avancer(float tempsCible);

    const Jeu& Partie() const { return jeu; }

    // Avance (négative) ou retard du joueur à sa dernière ligne, en secondes. nullopt avant la première.
    std::optional<float> Ecart(int lignes, float temps) const;

private:
    PartieEnregistree partie;
    Jeu jeu;
    std::size_t suivante = 0;
};
