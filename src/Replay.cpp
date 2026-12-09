#include "Replay.h"

#include "Fichiers.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>

namespace {

constexpr std::string_view SIGNATURE = "TETRISR1";
// Signature, graine, paramètres (4 octets + sprintLignes), score, lignes, temps, nombre de commandes
constexpr std::size_t TAILLE_ENTETE = 8 + 4 + 8 + 8 + 4 + 4 + 4;
constexpr std::size_t TAILLE_COMMANDE = 6;
constexpr std::size_t COMMANDES_MAX = 2'000'000; // même borne que le journal du Jeu
constexpr float DT_MAX = 1.f;
constexpr float DELAI_MAX = 5.f;
constexpr auto DERNIERE_COMMANDE = Commande::Type::ChoisirCarte;

// Entiers écrits octet par octet, poids faible d'abord : le fichier ne dépend pas de la machine
template <typename T>
void Ecrire(std::string& sortie, T valeur) {
    auto bits = static_cast<std::uint64_t>(valeur);
    for (std::size_t i = 0; i < sizeof(T); i++) {
        sortie.push_back(static_cast<char>(bits & 0xFFu));
        bits >>= 8;
    }
}

// Lecteur borné : l'appelant a vérifié la taille totale avant de lire
class Lecteur {
public:
    explicit Lecteur(std::string_view contenu) : reste(contenu) {}

    template <typename T>
    T Lire() {
        std::uint64_t bits = 0;
        for (std::size_t i = 0; i < sizeof(T); i++)
            bits |= static_cast<std::uint64_t>(static_cast<unsigned char>(reste[i])) << (8 * i);
        reste.remove_prefix(sizeof(T));
        return static_cast<T>(bits);
    }

private:
    std::string_view reste;
};

bool CommandeValide(const Commande& c) {
    const auto dans = [](int valeur, int min, int max) { return valeur >= min && valeur <= max; };
    switch (c.type) {
        case Commande::Type::Deplacer:     return dans(c.argument, -1, 1);
        case Commande::Type::Tourner:      return dans(c.argument, 0, 1);
        case Commande::Type::ChoisirCarte: return dans(c.argument, 0, static_cast<int>(CARTES_PROPOSEES) - 1);
        case Commande::Type::Temps:        return std::isfinite(c.valeur) && c.valeur >= 0.f && c.valeur <= DT_MAX;
        case Commande::Type::DelaiVerrouillage:
            return std::isfinite(c.valeur) && c.valeur >= 0.f && c.valeur <= DELAI_MAX;
        case Commande::Type::Dechets:
            return dans(c.argument, 0, cst::DECHETS_MAX) && std::isfinite(c.valeur) && c.valeur >= 0.f &&
                   c.valeur < static_cast<float>(cst::LARGEUR);
        case Commande::Type::DescenteDouce:
        case Commande::Type::ChuteRapide:
        case Commande::Type::Garder:
        case Commande::Type::Victoire:     return true;
    }
    return false;
}

// Rejoue la partie : son résultat doit être celui annoncé. Note le temps de chaque ligne au passage.
bool Verifier(PartieEnregistree& partie) {
    Jeu jeu(partie.journal.graine, partie.journal.parametres);
    int lignes = 0;
    for (const Commande& c : partie.journal.commandes) {
        jeu.Rejouer(c);
        jeu.ViderEvenements();
        for (; lignes < jeu.Lignes(); lignes++) partie.tempsLignes.push_back(jeu.Temps());
    }
    return jeu.Score() == partie.resultat.score && jeu.Lignes() == partie.resultat.lignes &&
           static_cast<int>(std::lround(jeu.Temps() * 1000.f)) == partie.resultat.tempsMs;
}

} // namespace

namespace replay {

std::filesystem::path CheminFichier(Mode mode) {
    return fichiers::DossierDonnees() / ("record_" + std::string(mode::Identifiant(mode)) + ".rep");
}

std::string Serialiser(const Enregistrement& journal, const EntreeClassement& resultat) {
    std::string sortie;
    sortie.reserve(TAILLE_ENTETE + TAILLE_COMMANDE * journal.commandes.size());
    sortie += SIGNATURE;
    Ecrire<std::uint32_t>(sortie, journal.graine);
    Ecrire<std::uint8_t>(sortie, static_cast<std::uint8_t>(journal.parametres.mode));
    Ecrire<std::uint8_t>(sortie, static_cast<std::uint8_t>(journal.parametres.niveauDepart));
    Ecrire<std::uint8_t>(sortie, static_cast<std::uint8_t>(journal.parametres.niveauIA));
    Ecrire<std::uint8_t>(sortie, 0);
    Ecrire<std::uint32_t>(sortie, static_cast<std::uint32_t>(journal.parametres.sprintLignes));
    Ecrire<std::int64_t>(sortie, resultat.score);
    Ecrire<std::int32_t>(sortie, resultat.lignes);
    Ecrire<std::int32_t>(sortie, resultat.tempsMs);
    Ecrire<std::uint32_t>(sortie, static_cast<std::uint32_t>(journal.commandes.size()));
    for (const Commande& c : journal.commandes) {
        Ecrire<std::uint8_t>(sortie, static_cast<std::uint8_t>(c.type));
        Ecrire<std::int8_t>(sortie, c.argument);
        Ecrire<std::uint32_t>(sortie, std::bit_cast<std::uint32_t>(c.valeur));
    }
    return sortie;
}

std::optional<PartieEnregistree> Analyser(std::string_view contenu) {
    if (contenu.size() < TAILLE_ENTETE || !contenu.starts_with(SIGNATURE)) return std::nullopt;

    Lecteur lecteur(contenu.substr(SIGNATURE.size()));
    PartieEnregistree partie;
    Enregistrement& journal = partie.journal;
    journal.graine = lecteur.Lire<std::uint32_t>();
    const int m = lecteur.Lire<std::uint8_t>();
    journal.parametres.niveauDepart = lecteur.Lire<std::uint8_t>();
    journal.parametres.niveauIA = lecteur.Lire<std::uint8_t>();
    static_cast<void>(lecteur.Lire<std::uint8_t>());
    const std::uint32_t sprintLignes = lecteur.Lire<std::uint32_t>();
    partie.resultat.score = lecteur.Lire<std::int64_t>();
    partie.resultat.lignes = lecteur.Lire<std::int32_t>();
    partie.resultat.tempsMs = lecteur.Lire<std::int32_t>();
    const std::uint32_t nombre = lecteur.Lire<std::uint32_t>();

    if (m >= NB_MODES || journal.parametres.niveauDepart > mode::NIVEAU_DEPART_MAX ||
        journal.parametres.niveauIA < mode::NIVEAU_IA_MIN || journal.parametres.niveauIA > mode::NIVEAU_IA_MAX ||
        sprintLignes == 0 || sprintLignes > 1000 || nombre > COMMANDES_MAX ||
        contenu.size() != TAILLE_ENTETE + TAILLE_COMMANDE * nombre)
        return std::nullopt;
    journal.parametres.mode = static_cast<Mode>(m);
    journal.parametres.sprintLignes = static_cast<int>(sprintLignes);

    journal.commandes.reserve(nombre);
    Lecteur commandes(contenu.substr(TAILLE_ENTETE));
    for (std::uint32_t i = 0; i < nombre; i++) {
        const auto type = commandes.Lire<std::uint8_t>();
        const auto argument = commandes.Lire<std::int8_t>();
        const auto bits = commandes.Lire<std::uint32_t>();
        if (type > static_cast<std::uint8_t>(DERNIERE_COMMANDE)) return std::nullopt;
        const Commande commande{static_cast<Commande::Type>(type), argument, std::bit_cast<float>(bits)};
        if (!CommandeValide(commande)) return std::nullopt;
        journal.commandes.push_back(commande);
    }
    if (!Verifier(partie)) return std::nullopt;
    return partie;
}

std::optional<PartieEnregistree> Charger(const std::filesystem::path& chemin) {
    const auto contenu = fichiers::LireTout(chemin, TAILLE_ENTETE + TAILLE_COMMANDE * COMMANDES_MAX);
    return contenu ? Analyser(*contenu) : std::nullopt;
}

bool Conserver(const std::filesystem::path& chemin, const Enregistrement& journal, const EntreeClassement& resultat) {
    if (const auto existante = Charger(chemin))
        if (!Classements::Meilleure(journal.parametres.mode, resultat, existante->resultat)) return true;
    return fichiers::EcrireAtomique(chemin, Serialiser(journal, resultat));
}

} // namespace replay

Fantome::Fantome(PartieEnregistree enregistree)
    : partie(std::move(enregistree)), jeu(partie.journal.graine, partie.journal.parametres) {}

void Fantome::Avancer(float tempsCible) {
    const auto& commandes = partie.journal.commandes;
    while (suivante < commandes.size()) {
        const Commande& c = commandes[suivante];
        if (c.type == Commande::Type::Temps && jeu.Temps() + c.valeur > tempsCible) break;
        jeu.Rejouer(c);
        suivante++;
    }
    jeu.ViderEvenements();
}

std::optional<float> Fantome::Ecart(int lignes, float temps) const {
    if (lignes <= 0 || partie.tempsLignes.empty()) return std::nullopt;
    const auto indice = std::min(static_cast<std::size_t>(lignes), partie.tempsLignes.size()) - 1;
    return temps - partie.tempsLignes[indice];
}
