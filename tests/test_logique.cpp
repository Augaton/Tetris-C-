// Tests de la logique du jeu, sans fenêtre ni SFML
#include "Bilans.h"
#include "Bot.h"
#include "Classements.h"
#include "Duel.h"
#include "Jeu.h"
#include "Match.h"
#include "MeilleurScore.h"
#include "Piece.h"
#include "Reglages.h"
#include "Repetition.h"
#include "Replay.h"
#include "Sac.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <span>
#include <string>
#include <vector>
#include <string_view>
#include <utility>

namespace {

int echecs = 0;

#define VERIFIER(condition)                                                          \
    do {                                                                             \
        if (!(condition)) {                                                          \
            std::cerr << __FILE__ << ':' << __LINE__ << " : " #condition " est faux\n"; \
            ++echecs;                                                                \
        }                                                                            \
    } while (0)

std::set<std::pair<int, int>> Ensemble(const Cases& cases) {
    std::set<std::pair<int, int>> resultat;
    for (const Case& c : cases) resultat.insert({c.x, c.y});
    return resultat;
}

int MinX(const Cases& cases) {
    return std::ranges::min(cases, {}, &Case::x).x;
}

int MinY(const Cases& cases) {
    return std::ranges::min(cases, {}, &Case::y).y;
}

// Trouve une graine qui donne `type` comme première pièce
Jeu AvecPremiere(TypePiece type, const Jeu::Grille& grille = {}, ParametresPartie parametres = {}) {
    for (unsigned graine = 0;; graine++) {
        Jeu jeu(graine, grille, parametres);
        if (jeu.PieceActive() == type) return jeu;
    }
}

// Grille dessinée, alignée en bas du plateau : « # » plein, « . » vide
Jeu::Grille Dessin(std::initializer_list<std::string_view> lignes) {
    Jeu::Grille grille{};
    size_t y = cst::HAUTEUR - lignes.size();
    for (const std::string_view ligne : lignes) {
        for (size_t x = 0; x < ligne.size() && x < cst::LARGEUR; x++) grille[y][x] = ligne[x] == '#' ? 1 : 0;
        y++;
    }
    return grille;
}

// Événement « Lignes » du dernier verrouillage, nullptr s'il n'y en a pas
const EvenementJeu* EvenementLignes(const Jeu& jeu) {
    for (const EvenementJeu& e : jeu.Evenements())
        if (e.type == EvenementJeu::Type::Lignes) return &e;
    return nullptr;
}

void TestSac() {
    Sac sac(42);
    for (int serie = 0; serie < 3; serie++) {
        std::set<TypePiece> vues;
        for (int i = 0; i < NB_TYPES; i++) vues.insert(sac.Tirer());
        VERIFIER(static_cast<int>(vues.size()) == NB_TYPES);
    }
}

void TestFormes() {
    for (int t = 0; t < NB_TYPES; t++) {
        const TypePiece type = static_cast<TypePiece>(t);
        VERIFIER(Ensemble(piece::Forme(type, 0)) == Ensemble(piece::Forme(type, 4)));
        VERIFIER(Ensemble(piece::Forme(type, -1)) == Ensemble(piece::Forme(type, 3)));
    }
    // États SRS de référence
    VERIFIER(Ensemble(piece::Forme(TypePiece::T, 1)) == Ensemble({{{1, 0}, {1, 1}, {2, 1}, {1, 2}}}));
    VERIFIER(Ensemble(piece::Forme(TypePiece::I, 1)) == Ensemble({{{2, 0}, {2, 1}, {2, 2}, {2, 3}}}));
    VERIFIER(Ensemble(piece::Forme(TypePiece::I, 2)) == Ensemble({{{0, 2}, {1, 2}, {2, 2}, {3, 2}}}));
    VERIFIER(Ensemble(piece::Forme(TypePiece::O, 1)) == Ensemble(piece::Forme(TypePiece::O, 0)));
}

void TestDeplacementsBornes() {
    Jeu jeu = AvecPremiere(TypePiece::T);
    for (int i = 0; i < 20; i++) jeu.Deplacer(-1);
    VERIFIER(MinX(jeu.CasesPiece()) == 0);
    VERIFIER(!jeu.Deplacer(-1));
}

void TestWallKick() {
    Jeu jeu = AvecPremiere(TypePiece::T);
    VERIFIER(jeu.Tourner(true)); // état R : la pièce occupe les colonnes 4 et 5
    while (jeu.Deplacer(-1)) {}
    VERIFIER(MinX(jeu.CasesPiece()) == 0);
    // R -> 2 sans décalage sortirait du plateau : le test SRS (+1, 0) doit réussir
    VERIFIER(jeu.Tourner(true));
    VERIFIER(MinX(jeu.CasesPiece()) == 0);
}

void TestLigneEtScore() {
    Jeu::Grille grille{};
    for (size_t x = 0; x < cst::LARGEUR; x++)
        if (x < 3 || x > 6) grille[cst::HAUTEUR - 1][x] = 1;
    grille[cst::HAUTEUR - 2][0] = 1; // reste après la ligne : pas de perfect clear

    Jeu jeu = AvecPremiere(TypePiece::I, grille);
    jeu.ChuteRapide();

    VERIFIER(jeu.Lignes() == 1);
    VERIFIER(jeu.Combo() == 1);
    // 18 cases de chute rapide * 2 + 100 pour la ligne + 50 de combo
    VERIFIER(jeu.Score() == 186);
    // La ligne effacée, le bloc du dessus est descendu d'un cran
    for (size_t x = 0; x < cst::LARGEUR; x++) VERIFIER(jeu.Plateau()[cst::HAUTEUR - 1][x] == (x == 0 ? 1 : 0));
    VERIFIER(!jeu.Perdu());

    // Événements pour les effets : chute, verrouillage puis ligne (avec son contenu d'avant effacement)
    const auto& ev = jeu.Evenements();
    VERIFIER(ev.size() == 3);
    if (ev.size() == 3) {
        VERIFIER(ev[0].type == EvenementJeu::Type::ChuteRapide && ev[0].distance == 18);
        VERIFIER(ev[1].type == EvenementJeu::Type::Verrouillage);
        VERIFIER(ev[2].type == EvenementJeu::Type::Lignes && ev[2].nbLignes == 1 && ev[2].lignes[0] == cst::HAUTEUR - 1);
        VERIFIER(ev[2].points == 150 && ev[2].contenu[0][0] == 1 && ev[2].contenu[0][4] == piece::Couleur(TypePiece::I));
    }
    jeu.ViderEvenements();
    VERIFIER(jeu.Evenements().empty());
}

void TestDefaite() {
    Jeu::Grille grille{};
    for (size_t y = cst::LIGNES_ZONE_LIMITE; y < cst::HAUTEUR; y++)
        for (size_t x = 0; x < cst::LARGEUR - 1; x++) grille[y][x] = 1; // pas de ligne complète

    Jeu jeu(1, grille);
    jeu.ChuteRapide();
    VERIFIER(jeu.Perdu());
}

void TestGarde() {
    Jeu jeu(7);
    const TypePiece premiere = jeu.PieceActive();
    const TypePiece suivante = jeu.PieceSuivante();

    // Autorisée même après être descendu
    for (int i = 0; i < 8; i++) jeu.DescenteDouce();
    jeu.Garder();
    VERIFIER(jeu.PieceGardee() == premiere);
    VERIFIER(jeu.PieceActive() == suivante);
    VERIFIER(MinY(jeu.CasesPiece()) <= 1);

    // Une seule fois par pièce
    jeu.Garder();
    VERIFIER(jeu.PieceActive() == suivante);

    // De nouveau possible après verrouillage
    jeu.ChuteRapide();
    VERIFIER(!jeu.GardeUtilisee());
}

void TestFileSuivantes() {
    // Une pièce posée : la première de la file apparaît et la file avance d'un cran
    Jeu jeu(11);
    const std::vector<TypePiece> avant(jeu.Suivantes().begin(), jeu.Suivantes().end());
    jeu.ChuteRapide();
    VERIFIER(jeu.PieceActive() == avant[0]);
    VERIFIER(std::ranges::equal(jeu.Suivantes().first<NB_SUIVANTES - 1>(), std::span(avant).subspan(1)));

    // Au départ, la pièce active et la file sortent du même sac de 7 : toutes différentes
    const Jeu neuf(12);
    std::set<TypePiece> vues{neuf.PieceActive()};
    vues.insert(neuf.Suivantes().begin(), neuf.Suivantes().end());
    VERIFIER(vues.size() == 1 + NB_SUIVANTES);
}

void TestGravite() {
    Jeu jeu(3);
    const int y = MinY(jeu.CasesPiece());
    jeu.MettreAJour(jeu.IntervalleGravite() / 2.f);
    VERIFIER(MinY(jeu.CasesPiece()) == y);
    jeu.MettreAJour(jeu.IntervalleGravite());
    VERIFIER(MinY(jeu.CasesPiece()) == y + 1);
    VERIFIER(jeu.IntervalleGravite() <= 1.f);

    // La gravité s'accélère à chaque niveau, sans palier
    for (int n = 1; n <= cst::NIVEAU_MAX; n++) {
        const Jeu lent(1, ParametresPartie{Mode::Marathon, n - 1}), vif(1, ParametresPartie{Mode::Marathon, n});
        VERIFIER(lent.Niveau() != vif.Niveau() || n > mode::NIVEAU_DEPART_MAX);
        if (n <= mode::NIVEAU_DEPART_MAX) VERIFIER(vif.IntervalleGravite() < lent.IntervalleGravite());
    }

    // Niveau rapide : plusieurs cases en une image, jusqu'au sol d'un coup (« 20G »)
    Jeu vingtG(3, ParametresPartie{Mode::Marathon, mode::NIVEAU_DEPART_MAX});
    VERIFIER(vingtG.IntervalleGravite() < 1.f / 60.f / 20.f);
    vingtG.MettreAJour(1.f / 60.f);
    VERIFIER(Ensemble(vingtG.CasesPiece()) == Ensemble(vingtG.CasesFantome()));

    // Cadence régulière : à 60 images/s, 30 intervalles de gravité donnent bien ~30 cases de chute
    Jeu regulier(3);
    const int depart = MinY(regulier.CasesPiece());
    const float intervalle = regulier.IntervalleGravite();
    const int images = static_cast<int>(std::lround(intervalle * 12.f * 60.f)); // 12 intervalles
    for (int i = 0; i < images; i++) regulier.MettreAJour(1.f / 60.f);
    VERIFIER(MinY(regulier.CasesPiece()) - depart >= 11);

    // Le numéro de pièce change à chaque apparition (animation du rendu)
    const int numero = regulier.NumeroPiece();
    regulier.ChuteRapide();
    VERIFIER(regulier.NumeroPiece() == numero + 1);
}

void TestRepetition() {
    RepetitionTouche touche(0.2f, 0.05f, 10);
    VERIFIER(touche.MettreAJour(0.1f) == 0); // non enfoncée
    touche.Appuyer();
    VERIFIER(touche.MettreAJour(0.01f) == 1); // appui immédiat
    VERIFIER(touche.MettreAJour(0.1f) == 0);  // pendant le délai initial
    VERIFIER(touche.MettreAJour(0.11f) == 1); // fin du délai
    VERIFIER(touche.MettreAJour(0.1f) == 2);  // deux intervalles
    VERIFIER(touche.MettreAJour(5.f) == 10);  // gros ralentissement : plafonné
    touche.Relacher();
    VERIFIER(touche.MettreAJour(1.f) == 0);

    // Intervalle nul : déplacement instantané jusqu'au maximum après le délai
    RepetitionTouche instantanee(0.1f, 0.f, 10);
    instantanee.Appuyer();
    VERIFIER(instantanee.MettreAJour(0.01f) == 1);
    VERIFIER(instantanee.MettreAJour(0.05f) == 0);
    VERIFIER(instantanee.MettreAJour(0.06f) == 10);
}

int CasesOccupees(const Jeu& jeu) {
    int total = 0;
    for (const auto& ligne : jeu.Plateau())
        for (int valeur : ligne) total += valeur != 0;
    return total;
}

void TestDelaiVerrouillage() {
    Jeu jeu(5);
    jeu.DefinirDelaiVerrouillage(0.5f);
    while (jeu.DescenteDouce()) {}

    jeu.MettreAJour(0.3f);
    VERIFIER(CasesOccupees(jeu) == 0); // pas encore verrouillée
    VERIFIER(jeu.ProgressionVerrouillage() > 0.f);

    // Un mouvement au sol relance le délai
    VERIFIER(jeu.Deplacer(1) || jeu.Deplacer(-1));
    VERIFIER(jeu.ProgressionVerrouillage() == 0.f);
    jeu.MettreAJour(0.3f);
    VERIFIER(CasesOccupees(jeu) == 0);

    jeu.MettreAJour(0.3f);
    VERIFIER(CasesOccupees(jeu) == 4);

    // Les relances sont limitées : la pièce finit par se verrouiller malgré les mouvements
    Jeu infini(6);
    infini.DefinirDelaiVerrouillage(0.5f);
    while (infini.DescenteDouce()) {}
    for (int i = 0; i < 100 && CasesOccupees(infini) == 0; i++) {
        infini.MettreAJour(0.1f);
        if (!infini.Deplacer(1)) infini.Deplacer(-1);
    }
    VERIFIER(CasesOccupees(infini) == 4);

    // Même en soulevant la pièce par des rotations (décalages SRS vers le haut), elle finit posée :
    // passé les 15 relances, le délai ne repart plus de zéro quand elle quitte le sol
    std::mt19937 rng(42);
    for (unsigned essai = 0; essai < 300; essai++) {
        Jeu::Grille terrain{};
        const size_t colonneVide = rng() % cst::LARGEUR; // aucune ligne pleine
        for (size_t x = 0; x < cst::LARGEUR; x++)
            for (size_t y = cst::HAUTEUR - rng() % 7; y < cst::HAUTEUR && x != colonneVide; y++) terrain[y][x] = 1;
        Jeu sol(essai, terrain);
        sol.DefinirDelaiVerrouillage(0.5f);
        while (sol.DescenteDouce()) {}
        const int avant = CasesOccupees(sol);
        int pas = 0;
        for (; pas < 1200 && CasesOccupees(sol) == avant && !sol.Fini(); pas++) {
            sol.MettreAJour(0.1f);
            sol.Tourner(pas % 2 == 0);
        }
        VERIFIER(pas < 1200); // posée en moins de 120 s de jeu
    }
}

void TestBareme() {
    // Ligne simple au niveau 4 : (100 + 50 de combo) × 5 ; chute directe à 2 points par case, quel que soit le niveau
    Jeu::Grille grille{};
    for (size_t x = 0; x < cst::LARGEUR; x++)
        if (x < 3 || x > 6) grille[cst::HAUTEUR - 1][x] = 1;
    grille[cst::HAUTEUR - 2][0] = 1; // pas de perfect clear
    Jeu jeu = AvecPremiere(TypePiece::I, grille, ParametresPartie{Mode::Marathon, 4});
    jeu.ChuteRapide();
    VERIFIER(jeu.Score() == 18 * 2 + (100 + 50) * 5);

    // Descente douce : 1 point par case
    Jeu douce(3, ParametresPartie{Mode::Marathon, 9});
    VERIFIER(douce.DescenteDouce() && douce.Score() == 1);

    // Perfect clear : Tetris qui vide le plateau, 800 + 2 000 + 50 de combo
    const Jeu::Grille quatre = Dessin({".#########", ".#########", ".#########", ".#########"});
    Jeu parfait = AvecPremiere(TypePiece::I, quatre);
    VERIFIER(parfait.Tourner(true));
    while (parfait.Deplacer(-1)) {}
    parfait.ChuteRapide();
    const EvenementJeu* e = EvenementLignes(parfait);
    VERIFIER(e && e->nbLignes == 4 && e->parfait && !e->dosADos && e->points == 800 + 2000 + 50);
    VERIFIER(CasesOccupees(parfait) == 0);
}

void TestTSpin() {
    // T-spin double : le T, tourné en dernier, se loge pointe en bas sous un surplomb
    const Jeu::Grille fente = Dessin({
        "...#......",
        "###...####",
        "####.#####",
    });
    Jeu jeu = AvecPremiere(TypePiece::T, fente);
    VERIFIER(jeu.Tourner(true)); // état R, au-dessus de la fente
    while (jeu.DescenteDouce()) {}
    VERIFIER(jeu.Tourner(true)); // R -> 2 : la pointe entre dans la fente
    jeu.ViderEvenements();
    jeu.ChuteRapide(); // déjà au sol : la dernière action reste la rotation
    const EvenementJeu* e = EvenementLignes(jeu);
    VERIFIER(e && e->tspin == TSpin::Complet && e->nbLignes == 2 && e->points == 1200 + 50);

    // Le même geste sans ligne pleine : T-spin seul, 400 points, ni ligne ni combo
    const Jeu::Grille trouee = Dessin({
        "...#......",
        "###...###.",
        "####.####.",
    });
    Jeu seul = AvecPremiere(TypePiece::T, trouee);
    seul.Tourner(true);
    while (seul.DescenteDouce()) {}
    seul.Tourner(true);
    const long long avant = seul.Score();
    seul.ViderEvenements();
    seul.ChuteRapide();
    e = EvenementLignes(seul);
    VERIFIER(e && e->tspin == TSpin::Complet && e->nbLignes == 0 && e->points == 400);
    VERIFIER(seul.Score() == avant + 400 && seul.Lignes() == 0 && seul.Combo() == 0);

    // Un T simplement lâché n'est pas un T-spin
    Jeu lache = AvecPremiere(TypePiece::T, fente);
    lache.ChuteRapide();
    e = EvenementLignes(lache);
    VERIFIER(!e || e->tspin == TSpin::Aucun);

    // Tetris puis T-spin mini simple : back-to-back, le mini vaut 1,5 fois plus
    const Jeu::Grille escalier = Dessin({".#########", ".#########", ".#########", ".#########", ".#########"});
    unsigned graine = 0;
    while (true) {
        const Jeu essai(graine, escalier);
        if (essai.PieceActive() == TypePiece::I && essai.PieceSuivante() == TypePiece::T) break;
        graine++;
    }
    Jeu suite(graine, escalier);
    VERIFIER(suite.Tourner(true));
    while (suite.Deplacer(-1)) {}
    suite.ChuteRapide();
    e = EvenementLignes(suite);
    VERIFIER(e && e->nbLignes == 4 && e->tspin == TSpin::Aucun && !e->dosADos && e->points == 800 + 50);

    // Le T à plat contre le mur, tourné dans la fente du coin (deuxième essai SRS) : pointe libre, mini
    VERIFIER(suite.PieceActive() == TypePiece::T);
    while (suite.Deplacer(-1)) {}
    while (suite.DescenteDouce()) {}
    VERIFIER(suite.Tourner(true));
    suite.ViderEvenements();
    suite.ChuteRapide();
    e = EvenementLignes(suite);
    VERIFIER(e && e->tspin == TSpin::Mini && e->nbLignes == 1 && e->dosADos && e->points == 200 * 3 / 2 + 50 * 2);
}

// Faux clavier pour tester le fichier de réglages sans SFML
const std::map<std::string, int, std::less<>> CODES = {{"Left", 1}, {"Right", 2}, {"A", 3}, {"P", 4}};

std::optional<int> CodeTest(std::string_view nom) {
    const auto it = CODES.find(nom);
    return it == CODES.end() ? std::nullopt : std::optional<int>(it->second);
}

std::string NomTest(int code) {
    for (const auto& [nom, c] : CODES)
        if (c == code) return nom;
    return "?";
}

void TestReglages() {
    Reglages defauts;
    defauts.AssignerTouche(Action::Gauche, 1);
    defauts.AssignerTouche(Action::Droite, 2);
    defauts.AssignerTouche(Action::Pause, 4);

    const Reglages r = reglages::Analyser("# commentaire\n"
                                          "das_ms = 9999\n"
                                          "arr_ms = abc\n"
                                          "  fantome=non  \n"
                                          "ligne sans egal\n"
                                          "touche.gauche = A, Left\n"
                                          "touche.pause =\n"
                                          "touche.droite = Inconnue\n"
                                          "touche.inexistante = A\n",
                                          defauts, CodeTest);
    VERIFIER(r.dasMs == Reglages::BORNES_DAS.max); // borné
    VERIFIER(r.arrMs == defauts.arrMs);            // invalide : défaut conservé
    VERIFIER(!r.fantome);
    VERIFIER(r.Touches(Action::Gauche)[0] == 3 && r.Touches(Action::Gauche)[1] == 1);
    VERIFIER(r.Touches(Action::Pause)[0] == AUCUNE_TOUCHE); // vide = aucune touche
    VERIFIER(r.Touches(Action::Droite)[0] == 2);            // nom inconnu : défaut conservé
    VERIFIER(r.ActionDe(3) == Action::Gauche);

    // Aller-retour par le fichier
    const Reglages relu = reglages::Analyser(reglages::Serialiser(r, NomTest), Reglages{}, CodeTest);
    VERIFIER(relu.dasMs == r.dasMs && relu.arrMs == r.arrMs && relu.fantome == r.fantome);
    VERIFIER(relu.effets == r.effets && relu.secousses == r.secousses);
    VERIFIER(relu.mouvementsFluides == r.mouvementsFluides && relu.synchroVerticale == r.synchroVerticale);
    const Reglages desactives = reglages::Analyser("mouvements_fluides = non\nsynchro_verticale = 0\nlimite_images = 144\n", Reglages{}, CodeTest);
    VERIFIER(desactives.limiteImages == 144);
    VERIFIER(reglages::Analyser("limite_images = 5\n", Reglages{}, CodeTest).limiteImages == 30);   // trop bas : relevé
    VERIFIER(reglages::Analyser("limite_images = 99999\n", Reglages{}, CodeTest).limiteImages == 500);
    VERIFIER(reglages::Analyser("limite_images = 0\n", Reglages{}, CodeTest).limiteImages == 0);

    // Manette, accessibilité, langue, mode : lecture et aller-retour
    const Reglages divers = reglages::Analyser("manette.gauche = Right, A\ndaltonien = oui\nmotifs = oui\ntaille_texte = 120\n"
                                               "langue = en\nmode = sprint\nniveau_depart = 50\nniveau_ia = 9\nfantome_course = non\nrotation_anticipee = oui\n",
                                               Reglages{}, CodeTest);
    VERIFIER(divers.Boutons(Action::Gauche)[0] == 2 && divers.Boutons(Action::Gauche)[1] == 3);
    VERIFIER(divers.ActionDe(3) == Action::Gauche); // trouvé dans la table de la manette
    VERIFIER(divers.daltonien && divers.motifs && divers.tailleTexte == 115 && divers.rotationAnticipee);
    VERIFIER(divers.langue == Langue::Anglais && divers.mode == Mode::Sprint && divers.niveauDepart == mode::NIVEAU_DEPART_MAX);
    VERIFIER(divers.niveauIA == mode::NIVEAU_IA_MAX && !divers.fantomeCourse && Reglages{}.fantomeCourse);
    const Reglages diversRelu = reglages::Analyser(reglages::Serialiser(divers, NomTest), Reglages{}, CodeTest);
    VERIFIER(diversRelu.manette == divers.manette && diversRelu.langue == divers.langue && diversRelu.mode == divers.mode);
    VERIFIER(diversRelu.tailleTexte == divers.tailleTexte && diversRelu.niveauDepart == divers.niveauDepart && diversRelu.niveauIA == divers.niveauIA &&
             diversRelu.fantomeCourse == divers.fantomeCourse);
    VERIFIER(!desactives.mouvementsFluides && !desactives.synchroVerticale);
    // Une valeur écrite avec son commentaire de fin de ligne se relit (limite_images en porte un)
    Reglages cadence;
    cadence.limiteImages = 144;
    VERIFIER(reglages::Analyser(reglages::Serialiser(cadence, NomTest), Reglages{}, CodeTest).limiteImages == 144);
    VERIFIER(reglages::Analyser("das_ms = 120 # a la main\n", Reglages{}, CodeTest).dasMs == 120);
    VERIFIER(relu.touches == r.touches);

    // Une touche ne peut servir qu'à une action
    Reglages conflit = r;
    conflit.AssignerTouche(Action::Droite, 1);
    VERIFIER(conflit.Touches(Action::Droite)[0] == 1 && conflit.Touches(Action::Droite)[1] == 2);
    VERIFIER(conflit.Touches(Action::Gauche)[0] == 3 && conflit.Touches(Action::Gauche)[1] == AUCUNE_TOUCHE);
}

// Contenus aléatoires (valides ou non) : jamais de plantage, valeurs toujours bornées, touches sans doublon
void TestAnalyseRobuste() {
    std::mt19937 rng(20260917);
    const std::string alphabet = std::string("=,#._- \t\r\n0123456789abcdefghijklmnopqrstuvwxyzLPARight") +
                                 std::string("\0\xff\xc3\xa9", 4);
    const char* debuts[] = {"das_ms = ", "arr_ms =", "touche.gauche = ", "touche.pause=", "fantome = ", "verrouillage_ms = -"};

    for (int essai = 0; essai < 3000; essai++) {
        std::string contenu;
        const int lignes = static_cast<int>(rng() % 12);
        for (int l = 0; l < lignes; l++) {
            if (rng() % 2) contenu += debuts[rng() % 6];
            const int longueur = static_cast<int>(rng() % 40);
            for (int c = 0; c < longueur; c++) contenu += alphabet[rng() % alphabet.size()];
            contenu += '\n';
        }

        const Reglages r = reglages::Analyser(contenu, Reglages{}, CodeTest);
        VERIFIER(r.dasMs == Reglages::BORNES_DAS.Limiter(r.dasMs));
        VERIFIER(r.arrMs == Reglages::BORNES_ARR.Limiter(r.arrMs));
        VERIFIER(r.descenteDouceMs == Reglages::BORNES_DESCENTE.Limiter(r.descenteDouceMs));
        VERIFIER(r.verrouillageMs == Reglages::BORNES_VERROUILLAGE.Limiter(r.verrouillageMs));

        std::map<int, int> utilisations;
        for (const auto& touchesAction : r.touches)
            for (int code : touchesAction)
                if (code != AUCUNE_TOUCHE) utilisations[code]++;
        for (const auto& [code, nombre] : utilisations) VERIFIER(nombre == 1 && code >= 1 && code <= 4);
    }
}

void TestModes() {
    // Sprint : terminé dès l'objectif atteint (ici 1 ligne), plus aucune action ensuite
    Jeu::Grille grille{};
    for (size_t x = 0; x < cst::LARGEUR; x++)
        if (x < 3 || x > 6) grille[cst::HAUTEUR - 1][x] = 1;
    ParametresPartie sprint{Mode::Sprint, 0, 1};
    unsigned graine = 0;
    while (Jeu(graine, grille, sprint).PieceActive() != TypePiece::I) graine++;
    Jeu jeuSprint(graine, grille, sprint);
    jeuSprint.MettreAJour(0.5f);
    jeuSprint.ChuteRapide();
    VERIFIER(jeuSprint.ObjectifAtteint() && jeuSprint.Fini() && !jeuSprint.Perdu());
    VERIFIER(!jeuSprint.Deplacer(1));
    const float tempsFinal = jeuSprint.Temps();
    jeuSprint.MettreAJour(1.f);
    VERIFIER(jeuSprint.Temps() == tempsFinal); // chronomètre arrêté
    VERIFIER(jeuSprint.Stats().pieces == 1 && jeuSprint.Stats().lignesParType[0] == 1);

    // Ultra : terminé au bout de 2 minutes
    // (un seul appel avance la gravité d'une case au plus : la pile n'a pas le temps de monter)
    Jeu ultra(2, ParametresPartie{Mode::Ultra});
    ultra.MettreAJour(119.5f);
    VERIFIER(!ultra.Fini() && ultra.TempsRestant() > 0.4f);
    ultra.MettreAJour(1.f);
    VERIFIER(ultra.ObjectifAtteint() && ultra.TempsRestant() == 0.f && ultra.Temps() == mode::ULTRA_DUREE_S);

    // Zen : pas de gravité, et la pile est vidée au lieu de perdre
    Jeu zen(3, ParametresPartie{Mode::Zen});
    const int y = MinY(zen.CasesPiece());
    zen.MettreAJour(30.f);
    VERIFIER(MinY(zen.CasesPiece()) == y);
    Jeu::Grille haute{};
    for (size_t yy = cst::LIGNES_ZONE_LIMITE; yy < cst::HAUTEUR; yy++)
        for (size_t x = 0; x < cst::LARGEUR - 1; x++) haute[yy][x] = 1;
    Jeu zenPlein(1, haute, ParametresPartie{Mode::Zen});
    zenPlein.ChuteRapide();
    VERIFIER(!zenPlein.Fini() && CasesOccupees(zenPlein) == 0);
    bool nettoyage = false;
    for (const auto& e : zenPlein.Evenements()) nettoyage |= e.type == EvenementJeu::Type::Nettoyage;
    VERIFIER(nettoyage);

    // Marathon : niveau de départ, gravité plus rapide
    Jeu rapide(4, ParametresPartie{Mode::Marathon, 5});
    VERIFIER(rapide.Niveau() == 5 && rapide.IntervalleGravite() < Jeu(4).IntervalleGravite());
    VERIFIER(Jeu(4, ParametresPartie{Mode::Marathon, 999}).Niveau() == mode::NIVEAU_DEPART_MAX);
}

void TestRejouer() {
    // Une partie jouée au hasard, rejouée depuis son journal, doit donner exactement le même résultat
    std::mt19937 rng(77);
    Jeu original(1234, ParametresPartie{Mode::Marathon, 3});
    original.ActiverEnregistrement();
    for (int i = 0; i < 4000 && !original.Fini(); i++) {
        switch (rng() % 8) {
            case 0: original.Deplacer(-1); break;
            case 1: original.Deplacer(1); break;
            case 2: original.Tourner(rng() % 2 == 0); break;
            case 3: original.DescenteDouce(); break;
            case 4: if (rng() % 10 == 0) original.ChuteRapide(); break;
            case 5: if (rng() % 20 == 0) original.Garder(); break;
            case 6: if (rng() % 50 == 0) original.DefinirDelaiVerrouillage(0.1f * static_cast<float>(rng() % 6)); break;
            default: break;
        }
        original.MettreAJour(1.f / 60.f + static_cast<float>(rng() % 5) * 0.001f);
    }

    const Enregistrement& journal = original.Journal();
    VERIFIER(journal.complet && journal.commandes.size() > 500);
    Jeu copie(journal.graine, journal.parametres);
    for (const Commande& c : journal.commandes) copie.Rejouer(c);

    VERIFIER(copie.Score() == original.Score());
    VERIFIER(copie.Lignes() == original.Lignes());
    VERIFIER(copie.Plateau() == original.Plateau());
    VERIFIER(copie.Temps() == original.Temps());
    VERIFIER(copie.Perdu() == original.Perdu());
    VERIFIER(copie.Stats().pieces == original.Stats().pieces);
    VERIFIER(original.Stats().pieces > 5);
}

void TestBilans() {
    Bilans b;
    Statistiques stats;
    stats.pieces = 40;
    stats.lignesParType = {3, 2, 1, 4};
    stats.comboMax = 5;
    b.AjouterPartie(Mode::Marathon, stats, 20, 90.5f);
    stats.pieces = 10;
    stats.comboMax = 3;
    stats.lignesParType = {0, 0, 0, 0};
    b.AjouterPartie(Mode::Marathon, stats, 4, 30.f);
    {   // durée infinie ou NaN : ni comportement indéfini ni total hors bornes
        Bilans c;
        c.AjouterPartie(Mode::Zen, stats, 1, std::numeric_limits<float>::infinity());
        c.AjouterPartie(Mode::Zen, stats, 1, std::numeric_limits<float>::quiet_NaN());
        VERIFIER(c.Du(Mode::Zen).tempsMs <= Bilans::LIMITE);
    }
    b.AjouterPartie(Mode::Sprint, Statistiques{}, 0, 12.f); // aucune pièce posée : ne compte pas
    const BilanMode& m = b.Du(Mode::Marathon);
    VERIFIER(m.parties == 2 && m.lignes == 24 && m.pieces == 50 && m.tempsMs == 120500 && m.tetris == 4 && m.comboMax == 5);
    VERIFIER(b.Du(Mode::Sprint).parties == 0);

    // Versus : la série suit les victoires d'affilée, par niveau d'IA
    b.AjouterVersus(3, true);
    b.AjouterVersus(3, true);
    b.AjouterVersus(3, false);
    b.AjouterVersus(3, true);
    b.AjouterVersus(1, true);
    VERIFIER(b.Versus(3).victoires == 3 && b.Versus(3).defaites == 1 && b.Versus(3).serie == 1 && b.Versus(3).meilleureSerie == 2);
    VERIFIER(b.Versus(1).victoires == 1 && b.Versus(2).victoires == 0);

    // Aller-retour par le texte
    const Bilans relu = Bilans::Analyser(b.Serialiser());
    VERIFIER(relu.Du(Mode::Marathon).pieces == 50 && relu.Du(Mode::Marathon).comboMax == 5 && relu.Du(Mode::Marathon).tempsMs == 120500);
    VERIFIER(relu.Versus(3).meilleureSerie == 2 && relu.Versus(3).serie == 1 && relu.Versus(3).defaites == 1);

    // Fichier édité à la main : lignes invalides ignorées, valeurs bornées, série cohérente
    const Bilans abime = Bilans::Analyser(
        "n'importe quoi\nmarathon;1;2\nmarathon;x;1;1;1;1;1\nsprint;-5;-5;-5;-5;-5;-5\nzen;1;2;3;4;5;99999999999\n"
        "ultra;99999999999999999999;1;1;1;1;1\nversus_ia;9;1;1;1;1\nversus_ia;2;3;4;99;99\n\r\n# commentaire\n"
        "marathon;7;70;700;7000;7;7\n");
    VERIFIER(abime.Du(Mode::Marathon).parties == 7 && abime.Du(Mode::Marathon).pieces == 700);
    VERIFIER(abime.Du(Mode::Sprint).parties == 0 && abime.Du(Mode::Ultra).parties == 0); // négatif, ou plus grand qu'un nombre
    VERIFIER(abime.Du(Mode::Zen).parties == 0); // combo hors des bornes d'un int : ligne ignorée
    VERIFIER(abime.Versus(2).serie == 3 && abime.Versus(2).meilleureSerie == 3 && abime.Versus(2).victoires == 3);
    VERIFIER(abime.Versus(5).victoires == 0);

    // Les compteurs se bloquent à la limite au lieu de déborder
    Bilans plein = Bilans::Analyser("marathon;1;1;" + std::to_string(Bilans::LIMITE) + ";1;1;1\n");
    stats.pieces = 5;
    plein.AjouterPartie(Mode::Marathon, stats, 1, 1.f);
    VERIFIER(plein.Du(Mode::Marathon).pieces == Bilans::LIMITE);

    // Fichier : écrit puis relu, absent ou illisible = bilans vides
    namespace fs = std::filesystem;
    const fs::path dossier = fs::temp_directory_path() / "tetris_tests_bilans";
    fs::remove_all(dossier);
    VERIFIER(bilans::Charger(dossier / "x" / "bilans.txt").Du(Mode::Marathon).parties == 0);
    VERIFIER(bilans::Sauvegarder(dossier / "x" / "bilans.txt", b));
    VERIFIER(bilans::Charger(dossier / "x" / "bilans.txt").Du(Mode::Marathon).lignes == 24);
    fs::remove_all(dossier);
}

void TestClassements() {
    Classements c;
    for (int i = 1; i <= 12; i++) c.Ajouter(Mode::Marathon, {i * 100LL, i, 1000, ""});
    VERIFIER(c.Table(Mode::Marathon).size() == Classements::TAILLE);
    VERIFIER(c.Premier(Mode::Marathon)->score == 1200);
    VERIFIER(c.Table(Mode::Marathon).back().score == 300);
    VERIFIER(c.Ajouter(Mode::Marathon, {50, 0, 0, ""}) == -1);       // trop faible
    VERIFIER(c.Ajouter(Mode::Marathon, {5000, 0, 0, ""}) == 0);       // nouveau premier

    // Sprint : le temps le plus court gagne
    c.Ajouter(Mode::Sprint, {0, 40, 90000, "2026-09-18 10:00"});
    VERIFIER(c.Ajouter(Mode::Sprint, {0, 40, 60000, "2026-09-18 10:05"}) == 0);
    VERIFIER(c.Premier(Mode::Sprint)->tempsMs == 60000);
    VERIFIER(c.Premier(Mode::Ultra) == nullptr);

    // Aller-retour par le fichier, et lignes invalides ignorées
    const std::string texte = c.Serialiser() + "sprint;0;40;-5;\n" + "ultra;abc;1;1;\n" + "zen;10;1;1;2026-09-18 <script>\n" +
                              "inconnu;1;1;1;\n" + "marathon;1\n" + "zen;7;1;1\n";
    const Classements relu = Classements::Analyser(texte);
    VERIFIER(relu.Table(Mode::Marathon).size() == Classements::TAILLE);
    VERIFIER(relu.Premier(Mode::Marathon)->score == 5000);
    VERIFIER(relu.Table(Mode::Sprint).size() == 2 && relu.Premier(Mode::Sprint)->date == "2026-09-18 10:05");
    VERIFIER(relu.Table(Mode::Ultra).empty());
    VERIFIER(relu.Table(Mode::Zen).size() == 1 && relu.Premier(Mode::Zen)->score == 7);

    const std::string date = classements::DateActuelle();
    VERIFIER(date.size() == 16 && date[4] == '-' && date[13] == ':');
}

// Fichiers de classement corrompus ou hostiles : jamais de plantage, tables toujours triées, bornées
// et sans valeur négative ni date douteuse
void TestClassementsRobustes() {
    std::mt19937 rng(424242);
    const std::string alphabet = std::string("marathonsprintultrazen;;;;0123456789-: \n\n#<>\\") + std::string("\0\xff\xe9", 3);
    const char* debuts[] = {"marathon;", "sprint;", "ultra;", "zen;", "sprint;0;40;", "marathon;99999999999999999999;"};

    for (int essai = 0; essai < 3000; essai++) {
        std::string contenu;
        const int lignes = static_cast<int>(rng() % 30);
        for (int l = 0; l < lignes; l++) {
            if (rng() % 2) contenu += debuts[rng() % 6];
            const int longueur = static_cast<int>(rng() % 50);
            for (int c = 0; c < longueur; c++) contenu += alphabet[rng() % alphabet.size()];
            contenu += '\n';
        }

        const Classements c = Classements::Analyser(contenu);
        for (int m = 0; m < NB_MODES; m++) {
            const Mode mode = static_cast<Mode>(m);
            const auto& table = c.Table(mode);
            VERIFIER(table.size() <= Classements::TAILLE);
            for (size_t i = 0; i < table.size(); i++) {
                VERIFIER(table[i].score >= 0 && table[i].lignes >= 0 && table[i].tempsMs >= 0 && table[i].date.size() <= 16);
                if (i > 0) VERIFIER(!Classements::Meilleure(mode, table[i], table[i - 1]));
            }
        }
    }
}

void TestMeilleurScore() {
    namespace fs = std::filesystem;
    const fs::path dossier = fs::temp_directory_path() / "tetris_tests_score";
    const fs::path fichier = dossier / "sous" / "score.txt";
    fs::remove_all(dossier);

    VERIFIER(meilleur_score::Charger(fichier) == 0);
    VERIFIER(meilleur_score::Sauvegarder(fichier, 12345));
    VERIFIER(meilleur_score::Charger(fichier) == 12345);
    VERIFIER(meilleur_score::Sauvegarder(fichier, 99));
    VERIFIER(meilleur_score::Charger(fichier) == 99);

    for (const char* invalide : {"abc", "-5", "12abc", "", "99999999999999999999999"}) {
        std::ofstream(fichier) << invalide;
        VERIFIER(meilleur_score::Charger(fichier) == 0);
    }
    // Fichier démesuré ou qui n'est pas un fichier ordinaire : ignoré
    std::ofstream(fichier) << std::string(200 * 1024, '7');
    VERIFIER(meilleur_score::Charger(fichier) == 0);
    VERIFIER(meilleur_score::Charger(dossier) == 0);

    // Un temporaire oublié par une écriture interrompue n'empêche pas de sauvegarder
    std::ofstream(fs::path(fichier) += ".tmp") << "reste";
    VERIFIER(meilleur_score::Sauvegarder(fichier, 42));
    VERIFIER(meilleur_score::Charger(fichier) == 42);
    VERIFIER(!fs::exists(fs::path(fichier) += ".tmp"));
    fs::remove_all(dossier);
}

// Rejoue un journal sur un Jeu neuf et compare l'état final
void VerifierRejeu(const Jeu& original) {
    const Enregistrement& journal = original.Journal();
    VERIFIER(journal.complet && journal.commandes.size() > 100);
    Jeu copie(journal.graine, journal.parametres);
    for (const Commande& c : journal.commandes) copie.Rejouer(c);
    VERIFIER(copie.Score() == original.Score() && copie.Lignes() == original.Lignes());
    VERIFIER(copie.Plateau() == original.Plateau() && copie.Temps() == original.Temps());
    VERIFIER(copie.Perdu() == original.Perdu() && copie.ObjectifAtteint() == original.ObjectifAtteint());
    VERIFIER(copie.DechetsEnAttente() == original.DechetsEnAttente());
    VERIFIER(copie.Ascension().palier == original.Ascension().palier && copie.Ascension().cartes == original.Ascension().cartes);
}

void TestVersus() {
    // Tetris vertical dans la colonne 9 ; un bloc isolé empêche le perfect clear
    Jeu::Grille quatre = Dessin({"#########.", "#########.", "#########.", "#########."});
    quatre[cst::HAUTEUR - 5][0] = 1;
    const auto tetris = [&](int enAttente) {
        Jeu jeu = AvecPremiere(TypePiece::I, quatre, ParametresPartie{.mode = Mode::Versus});
        jeu.RecevoirDechets(enAttente, 2);
        VERIFIER(jeu.DechetsEnAttente() == enAttente);
        VERIFIER(jeu.Tourner(true));
        while (jeu.Deplacer(1)) {}
        jeu.ChuteRapide();
        return jeu;
    };
    const Jeu libre = tetris(0);
    VERIFIER(EvenementLignes(libre) && EvenementLignes(libre)->attaque == 4 && libre.Stats().lignesEnvoyees == 4);
    // Les lignes effacées annulent d'abord les déchets en attente
    const Jeu partielle = tetris(3);
    VERIFIER(EvenementLignes(partielle)->attaque == 1 && partielle.DechetsEnAttente() == 0);
    const Jeu totale = tetris(6);
    VERIFIER(EvenementLignes(totale)->attaque == 0 && totale.DechetsEnAttente() == 2);
    // Et ils ne montent pas quand la pose efface quelque chose
    VERIFIER(totale.Plateau()[cst::HAUTEUR - 1][0] != cst::TUILE_DECHET);

    // Une pose qui n'efface rien fait monter les déchets, avec le trou à la colonne reçue
    Jeu monte = AvecPremiere(TypePiece::O, {}, ParametresPartie{.mode = Mode::Versus});
    monte.RecevoirDechets(3, 4);
    monte.ChuteRapide();
    VERIFIER(monte.DechetsEnAttente() == 0);
    for (size_t y = cst::HAUTEUR - 3; y < cst::HAUTEUR; y++)
        for (size_t x = 0; x < cst::LARGEUR; x++) VERIFIER(monte.Plateau()[y][x] == (x == 4 ? 0 : cst::TUILE_DECHET));
    bool signale = false;
    for (const auto& e : monte.Evenements()) signale |= e.type == EvenementJeu::Type::Dechets && e.nbLignes == 3;
    VERIFIER(signale);

    // Plus de DECHETS_MAX lignes en attente à la fois
    Jeu plafond(1, ParametresPartie{.mode = Mode::Versus});
    plafond.RecevoirDechets(15, 0);
    plafond.RecevoirDechets(15, 0);
    VERIFIER(plafond.DechetsEnAttente() == cst::DECHETS_MAX);

    // Victoire : la partie s'arrête sans défaite
    Jeu gagne(1, ParametresPartie{.mode = Mode::Versus});
    gagne.DeclarerVictoire();
    VERIFIER(gagne.ObjectifAtteint() && gagne.Fini() && !gagne.Perdu());
}

void TestDuel() {
    constexpr float DT = 1.f / 60.f;
    Duel duel(11);
    VERIFIER(duel.Joueur(0).PieceActive() == duel.Joueur(1).PieceActive()); // mêmes pièces
    // Le joueur 1 empile des lignes pleines seul (chute directe) : le joueur 2 reçoit des déchets, pas l'inverse
    Bot bot(5, 11);
    int recus = 0;
    for (int i = 0; i < 20000 && duel.Resultat() == Duel::Issue::EnCours; i++) {
        bot.Jouer(duel.Joueur(0), DT);
        duel.MettreAJour(DT);
        for (const auto& e : duel.Joueur(1).Evenements()) recus += e.type == EvenementJeu::Type::Dechets ? e.nbLignes : 0;
        VERIFIER(duel.Joueur(0).Stats().lignesEnvoyees >= 0);
        duel.Joueur(0).ViderEvenements();
        duel.Joueur(1).ViderEvenements();
    }
    VERIFIER(recus > 0);
    // Le joueur 2 n'a rien fait : il finit par perdre sous les déchets ou sous sa propre pile
    VERIFIER(duel.Resultat() == Duel::Issue::Joueur1);
    VERIFIER(duel.Joueur(0).ObjectifAtteint() && !duel.Joueur(1).ObjectifAtteint());
    // Une fois l'issue connue, plus rien n'avance
    const int pieces = duel.Joueur(0).Stats().pieces;
    duel.MettreAJour(DT);
    VERIFIER(duel.Joueur(0).Stats().pieces == pieces);
}

void TestMatch() {
    constexpr float DT = 1.f / 60.f;
    const ParametresPartie parametres{.mode = Mode::Versus, .niveauIA = 3};

    // Deux parties de même graine donnent la même IA ; une IA plus forte pose plus vite
    const auto piecesAvecNiveau = [&](int niveau) {
        Match match(9, niveau);
        Jeu joueur(9, parametres);
        for (int i = 0; i < 1500; i++) {
            match.MettreAJour(joueur, DT);
            joueur.ViderEvenements();
        }
        return match.Adversaire().Stats().pieces;
    };
    VERIFIER(piecesAvecNiveau(3) == piecesAvecNiveau(3));
    VERIFIER(piecesAvecNiveau(1) > 0 && piecesAvecNiveau(5) > piecesAvecNiveau(1));

    // Joueur et IA jouent : les déchets passent d'un plateau à l'autre, et le journal du joueur les rejoue
    Match match(7, 3);
    Bot joueurBot(4, 7);
    Jeu joueur(7, parametres);
    joueur.ActiverEnregistrement();
    int recus = 0;
    for (int i = 0; i < 12000 && !joueur.Fini(); i++) {
        joueurBot.Jouer(joueur, DT);
        joueur.MettreAJour(DT);
        match.MettreAJour(joueur, DT);
        for (const auto& e : joueur.Evenements()) recus += e.type == EvenementJeu::Type::Dechets ? e.nbLignes : 0;
        joueur.ViderEvenements();
    }
    VERIFIER(joueur.Stats().pieces > 20 && match.Adversaire().Stats().pieces > 20);
    VERIFIER(recus > 0 || joueur.Stats().lignesEnvoyees > 0 || match.Adversaire().Stats().lignesEnvoyees > 0);
    VerifierRejeu(joueur);

    // Le journal de l'IA rejoue sa partie, image par image avec celui du joueur (revisionnage du Versus)
    const Enregistrement& journalIA = match.JournalAdversaire();
    VERIFIER(journalIA.complet && journalIA.graine == 7 && journalIA.parametres.mode == Mode::Versus);
    Jeu copieJoueur(7, parametres);
    Jeu copieIA(journalIA.graine, journalIA.parametres);
    size_t suivanteIA = 0;
    for (const Commande& c : joueur.Journal().commandes) {
        copieJoueur.Rejouer(c);
        if (c.type != Commande::Type::Temps) continue;
        while (suivanteIA < journalIA.commandes.size()) {
            const Commande& ia = journalIA.commandes[suivanteIA++];
            copieIA.Rejouer(ia);
            if (ia.type == Commande::Type::Temps) break;
        }
    }
    VERIFIER(copieIA.Score() == match.Adversaire().Score() && copieIA.Plateau() == match.Adversaire().Plateau());
    VERIFIER(copieIA.Temps() == match.Adversaire().Temps() && copieIA.Perdu() == match.Adversaire().Perdu());
    VERIFIER(copieJoueur.Score() == joueur.Score());
}

// Un match complet entre deux IA : vrai si l'IA `fort` bat l'IA `faible` (le joueur est ici une IA, côté « joueur »)
bool Bat(int fort, int faible, unsigned graine) {
    constexpr float DT = 1.f / 60.f;
    Jeu joueur(graine, ParametresPartie{.mode = Mode::Versus, .niveauIA = faible});
    Match match(graine, faible);
    Bot bot(fort, graine ^ 0x1234u);
    for (int i = 0; i < 240 * 60 && !joueur.Fini() && !match.Adversaire().Fini(); i++) {
        bot.Jouer(joueur, DT);
        joueur.MettreAJour(DT);
        match.MettreAJour(joueur, DT);
        joueur.ViderEvenements();
    }
    return joueur.ObjectifAtteint();
}

void TestNiveauxIA() {
    // Mesuré sur 10 parties : le niveau 5 bat le 1 à tous les coups, le 3 bat le 1 presque toujours.
    // Un profil qui inverserait cet ordre rendrait le réglage du niveau trompeur.
    int cinqContreUn = 0, troisContreUn = 0, unContreCinq = 0;
    for (unsigned graine = 1; graine <= 6; graine++) {
        cinqContreUn += Bat(5, 1, graine) ? 1 : 0;
        troisContreUn += Bat(3, 1, graine) ? 1 : 0;
        unContreCinq += Bat(1, 5, graine) ? 1 : 0;
    }
    VERIFIER(cinqContreUn >= 5 && troisContreUn >= 4 && unContreCinq <= 1);
}

void TestAscension() {
    // Deux lignes à ouverture de 2 cases sous quatre lignes à ouverture d'1 case : un I puis un O font 6 lignes,
    // l'objectif du premier palier
    Jeu::Grille grille = Dessin({"#########.", "#########.", "#########.", "#########.", "####..####", "####..####"});
    unsigned graine = 0;
    for (;; graine++) {
        const Jeu essai(graine, grille, ParametresPartie{.mode = Mode::Ascension});
        if (essai.PieceActive() == TypePiece::I && essai.PieceSuivante() == TypePiece::O) break;
    }
    Jeu jeu(graine, grille, ParametresPartie{.mode = Mode::Ascension});
    VERIFIER(jeu.Ascension().palier == 1 && jeu.Ascension().ObjectifPalier() == 6);
    VERIFIER(jeu.Tourner(true));
    while (jeu.Deplacer(1)) {}
    jeu.ChuteRapide();
    VERIFIER(jeu.Lignes() == 4 && !jeu.ChoixEnAttente());
    jeu.ChuteRapide(); // le O comble les deux dernières lignes
    VERIFIER(jeu.Lignes() == 6 && jeu.ChoixEnAttente());

    // La partie attend : ni action ni temps qui passe
    const float temps = jeu.Temps();
    jeu.MettreAJour(5.f);
    VERIFIER(jeu.Temps() == temps && !jeu.Deplacer(1) && !jeu.Fini());

    // Trois cartes distinctes ; le choix donne le palier suivant et applique la carte
    const auto& propositions = jeu.Ascension().proposees;
    VERIFIER(propositions[0] != propositions[1] && propositions[1] != propositions[2] && propositions[0] != propositions[2]);
    const Carte choisie = propositions[1];
    const long long scoreAvant = jeu.Score();
    jeu.ChoisirCarte(1);
    VERIFIER(!jeu.ChoixEnAttente() && jeu.Ascension().palier == 2 && jeu.Ascension().Exemplaires(choisie) == 1);
    VERIFIER(jeu.Ascension().pourcentScore == 100 + carte::BonusScore(choisie) && jeu.Ascension().lignesPalier == 0);
    VERIFIER(jeu.Ascension().ObjectifPalier() == 7 && jeu.Score() == scoreAvant);
    jeu.MettreAJour(0.1f);
    VERIFIER(jeu.Temps() > temps); // le temps repart

    // Un choix hors attente est sans effet
    jeu.ChoisirCarte(0);
    VERIFIER(jeu.Ascension().palier == 2);

    // Partie jouée par l'IA, avec un choix à chaque palier : le journal rejoue cartes et déchets piégés
    constexpr float DT = 1.f / 60.f;
    Bot bot(5, 3);
    Jeu longue(42, ParametresPartie{.mode = Mode::Ascension});
    longue.ActiverEnregistrement();
    for (int i = 0; i < 30000 && !longue.Fini(); i++) {
        if (longue.ChoixEnAttente()) longue.ChoisirCarte(i % static_cast<int>(CARTES_PROPOSEES));
        bot.Jouer(longue, DT);
        longue.MettreAJour(DT);
        longue.ViderEvenements();
    }
    VERIFIER(longue.Ascension().palier >= 3);
    VerifierRejeu(longue);
}

void TestCartes() {
    const auto avec = [](Carte voulue) {
        // Une graine dont la première proposition contient la carte voulue, sur un terrain à 6 lignes prêtes
        const Jeu::Grille grille = Dessin({"#########.", "#########.", "#########.", "#########.", "####..####", "####..####"});
        for (unsigned graine = 0;; graine++) {
            Jeu jeu(graine, grille, ParametresPartie{.mode = Mode::Ascension});
            if (jeu.PieceActive() != TypePiece::I || jeu.PieceSuivante() != TypePiece::O) continue;
            jeu.Tourner(true);
            while (jeu.Deplacer(1)) {}
            jeu.ChuteRapide();
            jeu.ChuteRapide();
            const auto& p = jeu.Ascension().proposees;
            for (size_t i = 0; i < p.size(); i++)
                if (p[i] == voulue) {
                    jeu.ChoisirCarte(static_cast<int>(i));
                    return jeu;
                }
        }
    };

    const Jeu frein = avec(Carte::Frein);
    VERIFIER(frein.Ascension().decalageGravite == -cst::DECALAGE_GRAVITE_CARTE);
    const Jeu surregime = avec(Carte::Surregime);
    VERIFIER(surregime.IntervalleGravite() < frein.IntervalleGravite());
    const Jeu filet = avec(Carte::Filet);
    VERIFIER(filet.Ascension().filets == 1);
    const Jeu brouillard = avec(Carte::Brouillard);
    VERIFIER(brouillard.SuivantesVisibles() == static_cast<size_t>(cst::SUIVANTES_BROUILLARD));
    VERIFIER(brouillard.Ascension().pourcentScore == 150);
    const Jeu sansOmbre = avec(Carte::SansOmbre);
    VERIFIER(sansOmbre.PieceFantomeMasquee());
    const Jeu vertige = avec(Carte::Vertige);
    VERIFIER(vertige.Ascension().pourcentScore == 200 && vertige.Retournement() == 0.f);

    // Double réserve : deux emplacements
    Jeu doubleReserve = avec(Carte::DoubleReserve);
    doubleReserve.Garder();
    VERIFIER(doubleReserve.PieceGardee() && !doubleReserve.PieceGardeeSeconde());

    // Il y a toujours au moins CARTES_PROPOSEES cartes à proposer
    int cumulables = 0;
    for (int i = 0; i < NB_CARTES; i++) cumulables += carte::Cumulable(static_cast<Carte>(i)) ? 1 : 0;
    VERIFIER(cumulables >= static_cast<int>(CARTES_PROPOSEES));
}

void TestBot() {
    // Le coup choisi est une pose réelle, à tous les niveaux
    for (int niveau = mode::NIVEAU_IA_MIN; niveau <= mode::NIVEAU_IA_MAX; niveau++) {
        const auto graine = static_cast<unsigned>(niveau);
        std::mt19937 hasard(graine);
        const Jeu jeu(graine, ParametresPartie{.mode = Mode::Versus});
        const auto coup = ia::Choisir(jeu, ia::ProfilDe(niveau), hasard);
        VERIFIER(coup.has_value());
    }
    // Une partie sans fin de l'IA de niveau 5 : plus de 100 pièces posées avant de perdre, sans rien de hors bornes
    Bot bot(5, 11);
    Jeu jeu(11, ParametresPartie{.mode = Mode::Versus});
    for (int i = 0; i < 20000 && !jeu.Fini(); i++) {
        bot.Jouer(jeu, 1.f / 60.f);
        jeu.MettreAJour(1.f / 60.f);
        jeu.ViderEvenements();
    }
    VERIFIER(jeu.Stats().pieces > 100);
}

void TestReplay() {
    constexpr float DT = 1.f / 60.f;
    Bot bot(4, 5);
    Jeu jeu(5, ParametresPartie{.mode = Mode::Marathon});
    jeu.ActiverEnregistrement();
    for (int i = 0; i < 6000 && !jeu.Fini(); i++) {
        bot.Jouer(jeu, DT);
        jeu.MettreAJour(DT);
        jeu.ViderEvenements();
    }
    const EntreeClassement resultat{jeu.Score(), jeu.Lignes(), static_cast<int>(std::lround(jeu.Temps() * 1000.f)), ""};
    const std::string contenu = replay::Serialiser(jeu.Journal(), resultat);

    const auto relue = replay::Analyser(contenu);
    VERIFIER(relue.has_value());
    if (relue) {
        VERIFIER(relue->resultat.score == resultat.score && relue->journal.commandes.size() == jeu.Journal().commandes.size());
        VERIFIER(static_cast<int>(relue->tempsLignes.size()) == jeu.Lignes());
        // Le fantôme, rejoué jusqu'à la fin, retrouve le résultat
        Fantome fantome(*relue);
        fantome.Avancer(1e9f);
        VERIFIER(fantome.Partie().Score() == jeu.Score());
    }

    // Fichier tronqué, résultat falsifié, octet corrompu, bêtises : rejetés
    VERIFIER(!replay::Analyser(contenu.substr(0, contenu.size() - 3)));
    VERIFIER(!replay::Analyser(""));
    VERIFIER(!replay::Analyser("TETRISR1"));
    EntreeClassement faux = resultat;
    faux.score += 1;
    VERIFIER(!replay::Analyser(replay::Serialiser(jeu.Journal(), faux)));
    std::string abime = contenu;
    abime[contenu.size() / 2] = static_cast<char>(abime[contenu.size() / 2] ^ 0x5A);
    VERIFIER(!replay::Analyser(abime) || replay::Analyser(abime)->resultat.score == resultat.score);

    // Conserver : écrit la première partie, ne garde ensuite que la meilleure
    namespace fs = std::filesystem;
    const fs::path dossier = fs::temp_directory_path() / "tetris_tests_replay";
    const fs::path fichier = dossier / "sous" / "record.rep";
    fs::remove_all(dossier);
    VERIFIER(!replay::Charger(fichier));
    VERIFIER(replay::Conserver(fichier, jeu.Journal(), resultat));
    VERIFIER(replay::Charger(fichier) && replay::Charger(fichier)->resultat.score == resultat.score);

    // Une partie plus courte, donc moins bien classée, ne remplace pas le record
    Bot autreBot(4, 5);
    Jeu courte(5, ParametresPartie{.mode = Mode::Marathon});
    courte.ActiverEnregistrement();
    for (int i = 0; i < 1500 && !courte.Fini(); i++) {
        autreBot.Jouer(courte, DT);
        courte.MettreAJour(DT);
        courte.ViderEvenements();
    }
    const EntreeClassement moins{courte.Score(), courte.Lignes(), static_cast<int>(std::lround(courte.Temps() * 1000.f)), ""};
    VERIFIER(moins.score < resultat.score);
    VERIFIER(replay::Conserver(fichier, courte.Journal(), moins));
    VERIFIER(replay::Charger(fichier)->resultat.score == resultat.score);
    fs::remove_all(dossier);
}

} // namespace

int main() {
    TestSac();
    TestFormes();
    TestDeplacementsBornes();
    TestWallKick();
    TestLigneEtScore();
    TestDefaite();
    TestGarde();
    TestFileSuivantes();
    TestGravite();
    TestRepetition();
    TestDelaiVerrouillage();
    TestBareme();
    TestTSpin();
    TestReglages();
    TestAnalyseRobuste();
    TestModes();
    TestRejouer();
    TestVersus();
    TestMatch();
    TestDuel();
    TestNiveauxIA();
    TestAscension();
    TestCartes();
    TestBot();
    TestReplay();
    TestBilans();
    TestClassements();
    TestClassementsRobustes();
    TestMeilleurScore();

    if (echecs == 0) std::cout << "Tous les tests passent\n";
    return echecs == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
