#include "Bilans.h"

#include "Fichiers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <sstream>
#include <string_view>
#include <vector>

namespace {

template <typename T>
bool Nombre(std::string_view texte, T& valeur) {
    const char* fin = texte.data() + texte.size();
    const auto [ptr, erreur] = std::from_chars(texte.data(), fin, valeur);
    return erreur == std::errc{} && ptr == fin;
}

void Ajouter(long long& total, long long valeur) {
    total = std::clamp(total + std::max(0LL, valeur), 0LL, Bilans::LIMITE);
}

std::vector<std::string> Champs(const std::string& ligne) {
    std::vector<std::string> champs;
    std::istringstream morceaux(ligne);
    std::string champ;
    while (champs.size() < 10 && std::getline(morceaux, champ, ';')) champs.push_back(champ);
    return champs;
}

int Borne(int valeur) {
    return std::clamp(valeur, 0, 1'000'000'000);
}

} // namespace

void Bilans::AjouterPartie(Mode mode, const Statistiques& stats, int lignes, float secondes) {
    if (stats.pieces <= 0) return;
    BilanMode& b = modes[static_cast<size_t>(mode)];
    Ajouter(b.parties, 1);
    Ajouter(b.lignes, lignes);
    Ajouter(b.pieces, stats.pieces);
    Ajouter(b.tempsMs, std::llround(static_cast<double>(std::clamp(secondes, 0.f, 1e9f)) * 1000.0));
    Ajouter(b.tetris, stats.lignesParType[3]);
    b.comboMax = std::max(b.comboMax, stats.comboMax);
}

void Bilans::AjouterVersus(int niveauIA, bool victoire) {
    BilanVersus& b = versus[static_cast<size_t>(std::clamp(niveauIA, mode::NIVEAU_IA_MIN, mode::NIVEAU_IA_MAX) - 1)];
    if (victoire) {
        b.victoires = std::min(b.victoires + 1, 1'000'000'000);
        b.serie = std::min(b.serie + 1, 1'000'000'000);
        b.meilleureSerie = std::max(b.meilleureSerie, b.serie);
    } else {
        b.defaites = std::min(b.defaites + 1, 1'000'000'000);
        b.serie = 0;
    }
}

const BilanVersus& Bilans::Versus(int niveauIA) const {
    return versus[static_cast<size_t>(std::clamp(niveauIA, mode::NIVEAU_IA_MIN, mode::NIVEAU_IA_MAX) - 1)];
}

std::string Bilans::Serialiser() const {
    std::ostringstream sortie;
    sortie << "# Bilans de Tetris\n# mode;parties;lignes;pieces;temps_ms;tetris;combo_max\n"
           << "# versus;niveau;victoires;defaites;serie;meilleure_serie\n";
    for (int m = 0; m < NB_MODES; m++) {
        const BilanMode& b = modes[static_cast<size_t>(m)];
        if (b.parties == 0) continue;
        sortie << mode::Identifiant(static_cast<Mode>(m)) << ';' << b.parties << ';' << b.lignes << ';' << b.pieces << ';'
               << b.tempsMs << ';' << b.tetris << ';' << b.comboMax << '\n';
    }
    for (int n = 0; n < mode::NIVEAU_IA_MAX; n++) {
        const BilanVersus& b = versus[static_cast<size_t>(n)];
        if (b.victoires + b.defaites == 0) continue;
        sortie << "versus_ia;" << n + 1 << ';' << b.victoires << ';' << b.defaites << ';' << b.serie << ';'
               << b.meilleureSerie << '\n';
    }
    return sortie.str();
}

Bilans Bilans::Analyser(const std::string& contenu) {
    Bilans resultat;
    std::istringstream flux(contenu);
    std::string ligne;
    while (std::getline(flux, ligne)) {
        if (!ligne.empty() && ligne.back() == '\r') ligne.pop_back();
        if (ligne.empty() || ligne[0] == '#') continue;
        const std::vector<std::string> c = Champs(ligne);

        if (c[0] == "versus_ia") {
            int niveau = 0;
            BilanVersus b;
            if (c.size() != 6 || !Nombre(c[1], niveau) || niveau < mode::NIVEAU_IA_MIN || niveau > mode::NIVEAU_IA_MAX ||
                !Nombre(c[2], b.victoires) || !Nombre(c[3], b.defaites) || !Nombre(c[4], b.serie) ||
                !Nombre(c[5], b.meilleureSerie))
                continue;
            b = {Borne(b.victoires), Borne(b.defaites), Borne(b.serie), Borne(b.meilleureSerie)};
            b.serie = std::min(b.serie, b.victoires); // une série ne dépasse pas les victoires
            b.meilleureSerie = std::clamp(b.meilleureSerie, b.serie, b.victoires);
            resultat.versus[static_cast<size_t>(niveau - 1)] = b;
            continue;
        }

        const auto m = mode::DepuisIdentifiant(c[0]);
        BilanMode b;
        if (!m || c.size() != 7 || !Nombre(c[1], b.parties) || !Nombre(c[2], b.lignes) || !Nombre(c[3], b.pieces) ||
            !Nombre(c[4], b.tempsMs) || !Nombre(c[5], b.tetris) || !Nombre(c[6], b.comboMax))
            continue;
        for (long long* v : {&b.parties, &b.lignes, &b.pieces, &b.tempsMs, &b.tetris}) *v = std::clamp(*v, 0LL, LIMITE);
        b.comboMax = Borne(b.comboMax);
        resultat.modes[static_cast<size_t>(*m)] = b;
    }
    return resultat;
}

namespace bilans {

std::filesystem::path CheminFichier() {
    return fichiers::DossierDonnees() / "bilans.txt";
}

Bilans Charger(const std::filesystem::path& chemin) {
    const auto contenu = fichiers::LireTout(chemin);
    return contenu ? Bilans::Analyser(*contenu) : Bilans{};
}

bool Sauvegarder(const std::filesystem::path& chemin, const Bilans& bilans) {
    return fichiers::EcrireAtomique(chemin, bilans.Serialiser());
}

} // namespace bilans
