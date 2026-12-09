#include "Jeu.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

bool Pleine(const std::array<int, cst::LARGEUR>& ligne) {
    return std::ranges::all_of(ligne, [](int v) { return v != 0; });
}

bool Occupee(const std::array<int, cst::LARGEUR>& ligne) {
    return std::ranges::any_of(ligne, [](int v) { return v != 0; });
}

} // namespace

Jeu::Jeu(unsigned graineInitiale, const Grille& depart, ParametresPartie parametresPartie)
    : grille(depart), parametres(parametresPartie), graine(graineInitiale), sac(graineInitiale) {
    evenements.reserve(32);
    parametres.niveauDepart = std::clamp(parametres.niveauDepart, 0, mode::NIVEAU_DEPART_MAX);
    parametres.niveauIA = std::clamp(parametres.niveauIA, mode::NIVEAU_IA_MIN, mode::NIVEAU_IA_MAX);
    if (parametres.mode == Mode::Marathon) niveau = parametres.niveauDepart;
    const TypePiece premiere = sac.Tirer();
    for (TypePiece& piece : suivantes) piece = sac.Tirer();
    Apparaitre(premiere);
}

void Jeu::ActiverEnregistrement() {
    enregistrer = true;
    journal = {graine, parametres, {}, true};
    journal.commandes.reserve(1 << 14);
    Noter(Commande::Type::DelaiVerrouillage, 0, delaiVerrouillage);
}

void Jeu::Noter(Commande::Type type, int argument, float valeur) {
    if (!enregistrer) return;
    if (journal.commandes.size() >= JOURNAL_MAX) {
        journal.complet = false;
        return;
    }
    journal.commandes.push_back({type, static_cast<std::int8_t>(argument), valeur});
}

void Jeu::Rejouer(const Commande& c) {
    switch (c.type) {
        case Commande::Type::Deplacer:          Deplacer(c.argument); break;
        case Commande::Type::DescenteDouce:     DescenteDouce(); break;
        case Commande::Type::ChuteRapide:       ChuteRapide(); break;
        case Commande::Type::Tourner:           Tourner(c.argument != 0); break;
        case Commande::Type::Garder:            Garder(); break;
        case Commande::Type::Temps:             MettreAJour(c.valeur); break;
        case Commande::Type::DelaiVerrouillage: DefinirDelaiVerrouillage(c.valeur); break;
        case Commande::Type::Dechets:           RecevoirDechets(c.argument, static_cast<int>(c.valeur)); break;
        case Commande::Type::Victoire:          DeclarerVictoire(); break;
        case Commande::Type::ChoisirCarte:      ChoisirCarte(c.argument); break;
    }
}

void Jeu::DefinirDelaiVerrouillage(float secondes) {
    delaiVerrouillage = secondes < 0.f ? 0.f : secondes;
    Noter(Commande::Type::DelaiVerrouillage, 0, delaiVerrouillage);
}

float Jeu::TempsRestant() const {
    return parametres.mode == Mode::Ultra ? std::max(0.f, mode::ULTRA_DUREE_S - temps) : 0.f;
}

void Jeu::Signaler(const EvenementJeu& evenement) {
    if (evenements.size() >= 32) evenements.erase(evenements.begin()); // personne ne les lit (tests)
    evenements.push_back(evenement);
}

void Jeu::AjouterScore(long long points) {
    // Saturation plutôt que dépassement (comportement indéfini) sur une partie interminable
    const long long maximum = std::numeric_limits<long long>::max();
    score = (points > 0 && score > maximum - points) ? maximum : score + points;
}

Cases Jeu::Placer(const EtatPiece& piece) {
    Cases cases = piece::Forme(piece.type, piece.rotation);
    for (Case& c : cases) {
        c.x += piece.x;
        c.y += piece.y;
    }
    return cases;
}

bool Jeu::Libre(const Cases& cases) const {
    for (const Case& c : cases) {
        if (c.x < 0 || c.x >= cst::LARGEUR || c.y < 0 || c.y >= cst::HAUTEUR) return false;
        if (Cellule(c) != 0) return false;
    }
    return true;
}

bool Jeu::AuSol() const {
    EtatPiece dessous = active;
    dessous.y++;
    return !Libre(Placer(dessous));
}

void Jeu::ApresMouvement() {
    derniereRotation = false; // Tourner le remet à vrai après coup
    if (active.y > ligneLaPlusBasse) {
        ligneLaPlusBasse = active.y;
        reinitialisations = 0;
    }
    if (chronoVerrouillage > 0.f && reinitialisations < REINITIALISATIONS_MAX) {
        chronoVerrouillage = 0.f;
        reinitialisations++;
    }
}

Cases Jeu::CasesPiece() const {
    return Placer(active);
}

Cases Jeu::CasesFantome() const {
    EtatPiece fantome = active;
    while (true) {
        fantome.y++;
        if (!Libre(Placer(fantome))) break;
    }
    fantome.y--;
    return Placer(fantome);
}

void Jeu::Apparaitre(TypePiece type) {
    active = {type, 0, piece::ColonneDepart(type), 0};
    numeroPiece++;
    chronoGravite = 0.f;
    chronoVerrouillage = 0.f;
    reinitialisations = 0;
    ligneLaPlusBasse = 0;
    derniereRotation = false;
    if (!Libre(CasesPiece())) perdu = true;
}

bool Jeu::Deplacer(int dx) {
    Noter(Commande::Type::Deplacer, dx);
    if (Inactif()) return false;
    EtatPiece essai = active;
    essai.x += dx;
    if (!Libre(Placer(essai))) return false;
    active = essai;
    ApresMouvement();
    Signaler({.type = EvenementJeu::Type::Deplacement});
    return true;
}

bool Jeu::DescenteDouce() {
    Noter(Commande::Type::DescenteDouce);
    if (Inactif()) return false;
    EtatPiece essai = active;
    essai.y++;
    if (!Libre(Placer(essai))) return false;
    active = essai;
    ApresMouvement();
    AjouterScore(1);
    chronoGravite = 0.f;
    return true;
}

void Jeu::ChuteRapide() {
    Noter(Commande::Type::ChuteRapide);
    if (Inactif()) return;
    int distance = 0;
    EtatPiece essai = active;
    while (true) {
        essai.y++;
        if (!Libre(Placer(essai))) break;
        distance++;
    }
    active.y += distance;
    if (distance > 0) derniereRotation = false; // un T qui tombe après sa rotation ne fait pas de T-spin
    AjouterScore(2LL * distance);

    Signaler({.type = EvenementJeu::Type::ChuteRapide,
              .cases = CasesPiece(),
              .couleur = piece::Couleur(active.type),
              .distance = distance});

    Verrouiller();
}

bool Jeu::Tourner(bool horaire) {
    Noter(Commande::Type::Tourner, horaire ? 1 : 0);
    if (Inactif() || active.type == TypePiece::O) return false;

    EtatPiece tourne = active;
    tourne.rotation = (active.rotation + (horaire ? 1 : 3)) % 4;

    const auto decalages = piece::Decalages(active.type, active.rotation, horaire);
    for (size_t i = 0; i < decalages.size(); i++) {
        EtatPiece essai = tourne;
        essai.x += decalages[i].x;
        essai.y += decalages[i].y;
        if (Libre(Placer(essai))) {
            active = essai;
            ApresMouvement();
            derniereRotation = true;
            dernierDecalage = static_cast<int>(i);
            Signaler({.type = EvenementJeu::Type::Rotation});
            return true;
        }
    }
    return false;
}

void Jeu::Garder() {
    Noter(Commande::Type::Garder);
    if (Inactif() || gardeUtilisee) return;
    gardeUtilisee = true;
    Signaler({.type = EvenementJeu::Type::Garde});

    const TypePiece courante = active.type;
    if (garde && ascension.A(Carte::DoubleReserve) && !gardeSeconde) {
        // Second emplacement libre : la pièce y va, la suivante de la file entre en jeu
        gardeSeconde = courante;
        Apparaitre(Avancer());
    } else if (garde) {
        // La plus ancienne des pièces gardées revient en jeu
        Apparaitre(*garde);
        garde = gardeSeconde.value_or(courante);
        if (gardeSeconde) gardeSeconde = courante;
    } else {
        garde = courante;
        Apparaitre(Avancer());
    }
}

void Jeu::RecevoirDechets(int nombre, int colonne) {
    const int lignesRecues = std::clamp(nombre, 0, cst::DECHETS_MAX);
    Noter(Commande::Type::Dechets, lignesRecues, static_cast<float>(colonne));
    if (Fini() || lignesRecues == 0) return;
    dechetsEnAttente = std::min(dechetsEnAttente + lignesRecues, cst::DECHETS_MAX);
    colonneDechets = std::clamp(colonne, 0, cst::LARGEUR - 1);
}

void Jeu::DeclarerVictoire() {
    Noter(Commande::Type::Victoire);
    if (!Fini()) objectifAtteint = true;
}

void Jeu::ChoisirCarte(int indice) {
    Noter(Commande::Type::ChoisirCarte, indice);
    if (Fini() || !ascension.choixEnAttente) return;

    const Carte carte = ascension.proposees[static_cast<size_t>(std::clamp(indice, 0, static_cast<int>(CARTES_PROPOSEES) - 1))];
    ascension.cartes[static_cast<size_t>(carte)]++;
    ascension.pourcentScore += carte::BonusScore(carte);
    if (carte == Carte::Frein) ascension.decalageGravite -= cst::DECALAGE_GRAVITE_CARTE;
    if (carte == Carte::Surregime) ascension.decalageGravite += cst::DECALAGE_GRAVITE_CARTE;
    if (carte == Carte::Filet) ascension.filets++;
    if (carte == Carte::SacBeni) sac.AjouterBarre();

    // Les lignes en trop comptent pour le palier suivant
    ascension.lignesPalier = std::max(0, ascension.lignesPalier - ascension.ObjectifPalier());
    ascension.palier++;
    niveau = std::min(cst::NIVEAU_MAX, ascension.palier - 1);
    ascension.choixEnAttente = false;
    Signaler({.type = EvenementJeu::Type::Palier, .niveau = ascension.palier});
}

std::size_t Jeu::SuivantesVisibles() const {
    return ascension.A(Carte::Brouillard) ? cst::SUIVANTES_BROUILLARD : NB_SUIVANTES;
}

float Jeu::DelaiEffectif() const {
    return delaiVerrouillage * (ascension.A(Carte::Sursis) ? cst::BONUS_SURSIS : 1.f);
}

float Jeu::Retournement() const {
    if (!ascension.A(Carte::Vertige)) return 0.f;
    // Le plateau bascule au début des VERTIGE_DUREE_S dernières secondes du cycle et revient à la toute fin
    const float depuisDebut = ascension.chronoVertige - (cst::VERTIGE_PERIODE_S - cst::VERTIGE_DUREE_S);
    const float avantFin = cst::VERTIGE_PERIODE_S - ascension.chronoVertige;
    return std::clamp(std::min(depuisDebut, avantFin) / cst::VERTIGE_BASCULE_S, 0.f, 1.f);
}

float Jeu::AvantRetournement() const {
    if (!ascension.A(Carte::Vertige)) return 0.f;
    return std::max(0.f, cst::VERTIGE_PERIODE_S - cst::VERTIGE_DUREE_S - ascension.chronoVertige);
}

void Jeu::AvancerCartes(float dt) {
    if (ascension.A(Carte::Vertige))
        ascension.chronoVertige = std::fmod(ascension.chronoVertige + dt, cst::VERTIGE_PERIODE_S);
    if (ascension.A(Carte::RangeesPiegees)) {
        ascension.chronoRangees += dt;
        if (ascension.chronoRangees >= cst::RANGEE_PIEGEE_S) {
            ascension.chronoRangees -= cst::RANGEE_PIEGEE_S;
            dechetsEnAttente = std::min(dechetsEnAttente + 1, cst::DECHETS_MAX);
            colonneDechets = static_cast<int>(sac.Hasard(cst::LARGEUR));
        }
    }
}

void Jeu::ProposerCartes() {
    // Tirage sans remise parmi les cartes encore disponibles
    std::array<Carte, NB_CARTES> pioche{};
    size_t taille = 0;
    for (int i = 0; i < NB_CARTES; i++) {
        const Carte c = static_cast<Carte>(i);
        if (carte::Cumulable(c) || !ascension.A(c)) pioche[taille++] = c;
    }
    for (size_t i = 0; i < CARTES_PROPOSEES; i++) {
        const size_t j = i + sac.Hasard(static_cast<unsigned>(taille - i));
        std::swap(pioche[i], pioche[j]);
        ascension.proposees[i] = pioche[i];
    }
    ascension.choixEnAttente = true;
}

void Jeu::MonterDechets() {
    const int nombre = std::min(dechetsEnAttente, cst::DECHETS_PAR_POSE);
    if (nombre <= 0) return;
    dechetsEnAttente -= nombre;

    // Tout monte de `nombre` lignes ; ce qui dépasse en haut est perdu, et la limite fait perdre de toute façon
    std::shift_left(grille.begin(), grille.end(), nombre);
    for (size_t y = cst::HAUTEUR - static_cast<size_t>(nombre); y < cst::HAUTEUR; y++) {
        grille[y].fill(cst::TUILE_DECHET);
        grille[y][static_cast<size_t>(colonneDechets)] = 0;
    }
    Signaler({.type = EvenementJeu::Type::Dechets, .nbLignes = nombre});
}

bool Jeu::UtiliserFilet() {
    if (ascension.filets <= 0) return false;
    ascension.filets--;
    for (size_t y = 0; y < cst::HAUTEUR / 2; y++) grille[y].fill(0);
    Signaler({.type = EvenementJeu::Type::Filet});
    return true;
}

void Jeu::MettreAJour(float dt) {
    Noter(Commande::Type::Temps, 0, dt);
    if (Inactif()) return;

    temps += dt;
    if (parametres.mode == Mode::Ultra && temps >= mode::ULTRA_DUREE_S) {
        temps = mode::ULTRA_DUREE_S;
        objectifAtteint = true;
        return;
    }

    if (combo > 0) {
        comboRestant -= dt;
        if (comboRestant <= 0.f) {
            combo = 0;
            comboRestant = 0.f;
        }
    }
    AvancerCartes(dt);

    if (AuSol()) {
        // Au sol : la gravité ne fait rien, seul le délai de verrouillage compte
        chronoGravite = 0.f;
        chronoVerrouillage += dt;
        if (chronoVerrouillage >= DelaiEffectif()) Verrouiller();
        return;
    }

    // En l'air, le délai repart de zéro tant qu'il reste des relances. Après la dernière, il reprend où il
    // en était : une rotation qui soulève la pièce ne doit pas permettre de la garder en jeu sans fin.
    if (reinitialisations < REINITIALISATIONS_MAX) chronoVerrouillage = 0.f;
    if (parametres.mode == Mode::Zen) return; // pas de gravité : la pièce ne descend que si on le demande

    // On garde le reste du chrono : cadence de chute régulière, indépendante de la fréquence d'images.
    // Aux niveaux rapides, la pièce descend de plusieurs cases en une image, jusqu'au sol d'un coup.
    const float intervalle = IntervalleGravite();
    chronoGravite += dt;
    while (chronoGravite >= intervalle) {
        chronoGravite -= intervalle;
        active.y++;
        ApresMouvement();
        if (AuSol()) {
            chronoGravite = 0.f;
            break;
        }
    }
}

float Jeu::ProgressionVerrouillage() const {
    if (Fini() || delaiVerrouillage <= 0.f || !AuSol()) return 0.f;
    return std::min(1.f, chronoVerrouillage / DelaiEffectif());
}

float Jeu::IntervalleGravite() const {
    const auto n = static_cast<float>(std::clamp(niveau + ascension.decalageGravite, 0, cst::NIVEAU_MAX));
    return std::pow(cst::GRAVITE_BASE - cst::GRAVITE_PENTE * n, n);
}

void Jeu::Verrouiller() {
    const TSpin tspin = DetecterTSpin();
    const int couleur = piece::Couleur(active.type);
    for (const Case& c : CasesPiece()) Cellule(c) = couleur;
    stats.pieces++;

    Signaler({.type = EvenementJeu::Type::Verrouillage, .cases = CasesPiece(), .couleur = couleur});

    // Lignes pleines relevées avant l'effacement, pour les effets
    EvenementJeu lignesPleines{.type = EvenementJeu::Type::Lignes, .cases = CasesPiece(), .couleur = couleur};
    for (size_t y = 0; y < grille.size() && lignesPleines.nbLignes < 4; y++) {
        if (Pleine(grille[y])) {
            const auto n = static_cast<size_t>(lignesPleines.nbLignes++);
            lignesPleines.lignes[n] = static_cast<int>(y);
            lignesPleines.contenu[n] = grille[y];
        }
    }

    const int niveauAvant = niveau;
    const long long scoreAvant = score;
    const int effacees = EffacerLignes();
    if (effacees > 0 || tspin != TSpin::Aucun) {
        Marquer(effacees, tspin, lignesPleines);
        lignesPleines.points = score - scoreAvant;
        Signaler(lignesPleines);
    }
    if (effacees == 0) MonterDechets();
    if (niveau > niveauAvant) Signaler({.type = EvenementJeu::Type::Niveau, .niveau = niveau});

    if (parametres.mode == Mode::Sprint && lignes >= parametres.sprintLignes) {
        objectifAtteint = true;
        return;
    }

    // Perdu s'il reste un bloc au-dessus de la ligne limite ; en Zen, la pile est vidée à la place
    if (std::ranges::any_of(std::span(grille).first<cst::LIGNES_ZONE_LIMITE>(), Occupee)) {
        if (parametres.mode == Mode::Zen) {
            for (auto& ligne : grille) ligne.fill(0);
            Signaler({.type = EvenementJeu::Type::Nettoyage});
        } else if (!UtiliserFilet()) {
            perdu = true;
            return;
        }
    }

    gardeUtilisee = false;
    Apparaitre(Avancer());
}

TypePiece Jeu::Avancer() {
    const TypePiece prochaine = suivantes.front();
    std::shift_left(suivantes.begin(), suivantes.end(), 1);
    suivantes.back() = sac.Tirer();
    return prochaine;
}

int Jeu::EffacerLignes() {
    // Les lignes restantes descendent en gardant leur ordre ; autant de lignes vides apparaissent en haut
    size_t ecriture = grille.size();
    for (size_t y = grille.size(); y-- > 0;) {
        if (Pleine(grille[y])) continue;
        if (--ecriture != y) grille[ecriture] = grille[y];
    }
    for (size_t y = 0; y < ecriture; y++) grille[y].fill(0);
    return static_cast<int>(ecriture); // lignes effacées
}

TSpin Jeu::DetecterTSpin() const {
    if (active.type != TypePiece::T || !derniereRotation) return TSpin::Aucun;

    // Règle des trois coins : coins de la boîte 3 × 3 autour du centre du T. Murs et sol comptent comme pleins.
    const auto plein = [this](int x, int y) {
        return x < 0 || x >= cst::LARGEUR || y >= cst::HAUTEUR || (y >= 0 && Cellule({x, y}) != 0);
    };
    // Haut-gauche, haut-droit, bas-droit, bas-gauche : la pointe du T en rotation r regarde les coins r et r + 1
    const std::array<bool, 4> coins = {plein(active.x, active.y), plein(active.x + 2, active.y),
                                       plein(active.x + 2, active.y + 2), plein(active.x, active.y + 2)};
    if (std::ranges::count(coins, true) < 3) return TSpin::Aucun;

    const auto r = static_cast<size_t>(active.rotation);
    const bool pointeBloquee = coins[r] && coins[(r + 1) % 4];
    // Le cinquième essai SRS (une colonne et deux lignes) donne toujours un T-spin complet
    return pointeBloquee || dernierDecalage == 4 ? TSpin::Complet : TSpin::Mini;
}

void Jeu::Marquer(int nombre, TSpin tspin, EvenementJeu& evenement) {
    // Barème du standard, multiplié par le niveau (celui d'avant une éventuelle montée)
    constexpr std::array<long long, 5> LIGNES = {0, 100, 300, 500, 800};
    constexpr std::array<long long, 3> MINI = {100, 200, 400};
    constexpr std::array<long long, 4> COMPLET = {400, 800, 1200, 1600};
    constexpr std::array<long long, 5> PARFAIT = {0, 800, 1200, 1800, 2000};
    // Attaque en lignes de déchets : Tetris 4, T-spin deux par ligne, +1 en back-to-back
    constexpr std::array<int, 5> ATTAQUE_LIGNES = {0, 0, 1, 2, 4};
    constexpr std::array<int, 4> ATTAQUE_TSPIN = {0, 2, 4, 6};
    constexpr int ATTAQUE_PARFAIT = 10;
    const long long multiplicateur = niveau + 1;
    const auto n = static_cast<size_t>(std::clamp(nombre, 0, 4));
    evenement.tspin = tspin;

    long long points = tspin == TSpin::Complet ? COMPLET[std::min<size_t>(n, 3)]
                       : tspin == TSpin::Mini  ? MINI[std::min<size_t>(n, 2)]
                                               : LIGNES[n];
    if (n > 0) {
        // Back-to-back : un Tetris ou un T-spin qui efface, à la suite d'un autre. Un effacement
        // ordinaire interrompt la série ; un T-spin sans ligne ne la touche pas.
        const bool difficile = n == 4 || tspin != TSpin::Aucun;
        evenement.dosADos = difficile && dosADosActif;
        if (evenement.dosADos) points = points * 3 / 2;
        dosADosActif = difficile;

        evenement.parfait = std::ranges::none_of(grille, Occupee);
        if (evenement.parfait) points += n == 4 && evenement.dosADos ? 3200 : PARFAIT[n];

        combo++;
        comboRestant = cst::COMBO_DUREE_S;
        stats.lignesParType[n - 1]++;
        stats.comboMax = std::max(stats.comboMax, combo);
        points += 50LL * combo;

        // Les lignes attaquent d'abord les déchets en attente ; seul le reste part chez l'adversaire
        int attaque = tspin == TSpin::Complet ? ATTAQUE_TSPIN[std::min<size_t>(n, 3)]
                      : tspin == TSpin::Mini  ? static_cast<int>(n) - 1
                                              : ATTAQUE_LIGNES[n];
        if (evenement.dosADos) attaque++;
        if (evenement.parfait) attaque += ATTAQUE_PARFAIT;
        // Le combo est chronométré : il renforce une attaque, mais une suite de simples n'en devient pas une
        if (attaque > 0) attaque += std::min(2, (combo - 1) / 4);
        const int annulees = std::min(attaque, dechetsEnAttente);
        dechetsEnAttente -= annulees;
        evenement.attaque = attaque - annulees;
        stats.lignesEnvoyees += evenement.attaque;
    }
    AjouterScore(points * multiplicateur * ascension.pourcentScore / 100);

    lignes += nombre;
    // Seuls le Marathon et l'Ascension montent de niveau ; les autres modes gardent une gravité constante
    if (parametres.mode == Mode::Marathon)
        niveau = std::min(cst::NIVEAU_MAX, parametres.niveauDepart + lignes / cst::LIGNES_PAR_NIVEAU);
    if (parametres.mode == Mode::Ascension && !ascension.choixEnAttente) {
        ascension.lignesPalier += nombre;
        if (ascension.lignesPalier >= ascension.ObjectifPalier()) ProposerCartes();
    }
}
