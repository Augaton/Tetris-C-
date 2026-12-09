#include "Application.h"
#include "Bilans.h"
#include "Classements.h"
#include "Constantes.h"
#include "Duel.h"
#include "Effets.h"
#include "Jeu.h"
#include "Manette.h"
#include "Match.h"
#include "MeilleurScore.h"
#include "Menu.h"
#include "Rendu.h"
#include "Repetition.h"
#include "Replay.h"
#include "Texte.h"
#include "Touches.h"

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <optional>
#include <random>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace {

using Touche = sf::Keyboard::Key;

// Vrai si la touche du clavier ou l'entrée de manette est enfoncée en ce moment
bool EstEnfonce(int code) {
    if (manette::EstManette(code)) return manette::EstEnfonce(code);
    return code >= 0 && code < static_cast<int>(sf::Keyboard::KeyCount) && sf::Keyboard::isKeyPressed(static_cast<Touche>(code));
}

// Actions tenues, avec répétition gérée par le jeu (la répétition du système est désactivée)
struct Controles {
    RepetitionTouche horizontal;
    RepetitionTouche descente;
    std::array<bool, NB_ACTIONS> tenues{};
    int direction = 0; // -1 gauche, +1 droite : la dernière appuyée gagne

    explicit Controles(const Reglages& r)
        : horizontal(static_cast<float>(r.dasMs) / 1000.f, static_cast<float>(r.arrMs) / 1000.f, cst::LARGEUR),
          descente(static_cast<float>(r.descenteDouceMs) / 1000.f, static_cast<float>(r.descenteDouceMs) / 1000.f,
                   cst::HAUTEUR) {}

    bool Tenue(Action a) const { return tenues[static_cast<size_t>(a)]; }

    void Presser(int dir) {
        direction = dir;
        horizontal.Appuyer();
    }

    void Lacher(int dir) {
        if (direction != dir) return;
        if (Tenue(dir < 0 ? Action::Droite : Action::Gauche)) {
            direction = -dir; // l'autre direction est encore tenue
            horizontal.Appuyer();
        } else {
            direction = 0;
            horizontal.Relacher();
        }
    }

    // Après une pause : reprend en compte les touches et boutons encore enfoncés (leurs appuis
    // ont été reçus par le menu), pour que la pièce reparte sans relâcher puis réappuyer.
    void Resynchroniser(const Reglages& r) {
        for (int a = 0; a < NB_ACTIONS; a++) {
            bool enfoncee = false;
            for (int code : r.Touches(static_cast<Action>(a))) enfoncee |= code != AUCUNE_TOUCHE && EstEnfonce(code);
            for (int code : r.Boutons(static_cast<Action>(a))) enfoncee |= code != AUCUNE_TOUCHE && EstEnfonce(code);
            tenues[static_cast<size_t>(a)] = enfoncee;
        }
        if (Tenue(Action::Droite)) Presser(1);
        else if (Tenue(Action::Gauche)) Presser(-1);
        if (Tenue(Action::DescenteDouce)) descente.Appuyer();
    }
};

// Revisionnage : rejoue le journal d'une partie en temps réel, avec pause et vitesse réglable
// `journalIA` : celui de l'adversaire en Versus. Les deux journaux ont le même nombre de commandes `Temps`
// (une par image), donc l'IA avance d'une image chaque fois que le joueur en franchit une.
void RevoirPartie(Application& app, Menu& menu, Rendu& rendu, const Enregistrement& journal,
                  const Enregistrement* journalIA = nullptr) {
    Jeu jeu(journal.graine, journal.parametres);
    std::optional<Jeu> adversaire;
    if (journalIA) adversaire.emplace(journalIA->graine, journalIA->parametres);
    size_t suivanteIA = 0;
    Effets effets(app.police);
    rendu.DefinirRecord(0);

    size_t suivante = 0;
    double reserve = 0.0;  // temps de jeu disponible pour avancer dans le journal
    float tempsJeu = 0.f;  // horloge des animations, au rythme de la partie
    float vitesse = 1.f;
    bool enPause = false;

    sf::Text bandeau(app.police);
    bandeau.setStyle(sf::Text::Bold);
    sf::Clock horloge;

    while (app.fenetre.isOpen()) {
        const float dt = std::min(horloge.restart().asSeconds(), 0.25f);
        const bool fini = suivante >= journal.commandes.size();

        while (const std::optional evenement = menu.Lire()) {
            if (app.GererEvenement(*evenement)) continue;
            if (evenement->is<sf::Event::MouseButtonPressed>() && fini) return;
            const auto* touche = evenement->getIf<sf::Event::KeyPressed>();
            if (!touche) continue;
            switch (touche->code) {
                case Touche::Escape:
                case Touche::Backspace: return;
                case Touche::Enter:
                    if (fini) return;
                    enPause = !enPause;
                    break;
                case Touche::Space:
                case Touche::P: enPause = !enPause; break;
                case Touche::Left:
                case Touche::Down: vitesse = std::max(0.25f, vitesse / 2.f); break;
                case Touche::Right:
                case Touche::Up: vitesse = std::min(8.f, vitesse * 2.f); break;
                default: break;
            }
        }
        if (!app.fenetre.isOpen()) break;

        if (!enPause) reserve += static_cast<double>(dt * vitesse);
        while (suivante < journal.commandes.size()) {
            const Commande& c = journal.commandes[suivante];
            if (c.type == Commande::Type::Temps) {
                if (reserve < static_cast<double>(c.valeur)) break;
                reserve -= static_cast<double>(c.valeur);
                jeu.Rejouer(c);
                if (adversaire) {
                    while (suivanteIA < journalIA->commandes.size()) {
                        const Commande& ia = journalIA->commandes[suivanteIA++];
                        adversaire->Rejouer(ia);
                        if (ia.type == Commande::Type::Temps) break;
                    }
                    adversaire->ViderEvenements();
                }
                effets.Traiter(jeu.Evenements(), app.reglages);
                jeu.ViderEvenements();
                effets.MettreAJour(c.valeur);
                tempsJeu += c.valeur;
            } else {
                jeu.Rejouer(c);
            }
            suivante++;
        }
        if (suivante >= journal.commandes.size()) reserve = 0.0;

        app.fenetre.clear(theme::FOND_BAS);
        rendu.Dessiner(app.fenetre, jeu, tempsJeu, app.Echelle(), app.reglages, effets,
                       adversaire ? Rival{.jeu = &*adversaire, .fantome = false, .ecart = std::nullopt} : Rival{});

        const sf::String etat = suivante >= journal.commandes.size()
                                    ? TrU("FIN DU REPLAY · Entrée ou Échap pour revenir", "END OF REPLAY · Enter or Esc to go back")
                                    : TrU("REPLAY ", "REPLAY ") + Utf8(std::format("×{:g}", vitesse)) +
                                          (enPause ? TrU(" · EN PAUSE", " · PAUSED") : sf::String()) +
                                          TrU(" · Espace pause · ←→ vitesse · Échap quitter",
                                              " · Space pause · ←→ speed · Esc exit");
        bandeau.setString(etat);
        bandeau.setFillColor(sf::Color(255, 204, 0));
        PlacerTexteBorne(bandeau, 15, {static_cast<float>(cst::FENETRE_LARGEUR) / 2.f, 527.f}, app.Echelle(),
                         app.ZoneVisible().size.x - 20.f);
        app.fenetre.draw(bandeau);
        app.Afficher();
    }
}

Menu::Choix JouerPartie(Application& app, Menu& menu, Rendu& rendu, Classements& classements,
                        const std::filesystem::path& cheminClassements, Bilans& bilans,
                        const std::filesystem::path& cheminBilans, const ParametresPartie& parametres) {
    const unsigned graine = std::random_device{}();
    Jeu jeu(graine, parametres);
    jeu.ActiverEnregistrement();
    // Versus : l'IA reçoit les mêmes pièces que le joueur
    std::optional<Match> match;
    if (parametres.mode == Mode::Versus) match.emplace(graine, parametres.niveauIA);

    // Fantôme de course : la meilleure partie enregistrée du mode, si elle a été jouée avec les mêmes réglages
    // Ni en Versus (l'adversaire est l'IA) ni en Zen (pas d'objectif : rien à battre)
    const bool course = parametres.mode != Mode::Versus && parametres.mode != Mode::Zen;
    const std::filesystem::path cheminReplay = replay::CheminFichier(parametres.mode);
    std::optional<Fantome> fantome;
    if (course && app.reglages.fantomeCourse) {
        if (auto partie = replay::Charger(cheminReplay)) {
            const ParametresPartie& jouee = partie->journal.parametres;
            if (jouee.niveauDepart == parametres.niveauDepart && jouee.sprintLignes == parametres.sprintLignes)
                fantome.emplace(std::move(*partie));
        }
    }
    Effets effets(app.police);

    // Record à battre (le Sprint se joue au temps : pas de score doré)
    const EntreeClassement* premier = classements.Premier(parametres.mode);
    const long long record = parametres.mode != Mode::Sprint && premier ? premier->score : 0;
    rendu.DefinirRecord(record);
    bool recordAnnonce = record <= 0; // pas d'annonce pour la toute première partie

    Controles controles(app.reglages);
    sf::Clock horloge, animation;
    bool abandon = false;
    int pieceTraitee = jeu.NumeroPiece();

    // Partie montrée en miniature : l'IA, ou le fantôme avec son écart
    const auto rival = [&]() -> Rival {
        if (match) return {.jeu = &match->Adversaire(), .fantome = false, .ecart = std::nullopt};
        if (fantome) return {.jeu = &fantome->Partie(), .fantome = true, .ecart = fantome->Ecart(jeu.Lignes(), jeu.Temps())};
        return {};
    };

    const auto dessiner = [&](sf::RenderTarget& cible) {
        rendu.Dessiner(cible, jeu, animation.getElapsedTime().asSeconds(), app.Echelle(), app.reglages, effets,
                       rival());
    };

    // Après une pause ou un refus d'abandon : réglages éventuellement modifiés, touches relâchées, 3-2-1
    const auto reprendre = [&] {
        controles = Controles(app.reglages);
        jeu.DefinirDelaiVerrouillage(static_cast<float>(app.reglages.verrouillageMs) / 1000.f);
        menu.CompteARebours(app.Capturer(dessiner));
        controles.Resynchroniser(app.reglages);
        horloge.restart();
    };

    // Rotation et garde anticipées (IRS/IHS) : actions déjà tenues quand une nouvelle pièce apparaît,
    // appliquées avant qu'elle ne bouge (aux niveaux rapides, la gravité la pose au sol dans l'image)
    const auto anticiper = [&] {
        if (jeu.NumeroPiece() != pieceTraitee && app.reglages.rotationAnticipee && !jeu.Fini()) {
            if (controles.Tenue(Action::Garder)) jeu.Garder();
            if (controles.Tenue(Action::TournerHoraire)) jeu.Tourner(true);
            else if (controles.Tenue(Action::TournerAntiHoraire)) jeu.Tourner(false);
        }
        pieceTraitee = jeu.NumeroPiece();
    };

    jeu.DefinirDelaiVerrouillage(static_cast<float>(app.reglages.verrouillageMs) / 1000.f);

    while (!jeu.Fini() && !abandon && app.fenetre.isOpen()) {
        // Borné pour éviter un saut de plusieurs cases après un blocage de la fenêtre
        const float dt = std::min(horloge.restart().asSeconds(), 0.25f);
        bool pause = false;
        bool demandeAbandon = false;

        const auto appliquer = [&](Action action, bool appui) {
            controles.tenues[static_cast<size_t>(action)] = appui;
            if (appui) {
                switch (action) {
                    case Action::Gauche:             controles.Presser(-1);         break;
                    case Action::Droite:             controles.Presser(1);          break;
                    case Action::DescenteDouce:      controles.descente.Appuyer();  break;
                    case Action::ChuteRapide:        jeu.ChuteRapide();             break;
                    case Action::TournerHoraire:     jeu.Tourner(true);             break;
                    case Action::TournerAntiHoraire: jeu.Tourner(false);            break;
                    case Action::Garder:             jeu.Garder();                  break;
                    case Action::Pause:              pause = true;                  break;
                    case Action::Abandonner:         demandeAbandon = true;         break;
                }
            } else {
                switch (action) {
                    case Action::Gauche:        controles.Lacher(-1);            break;
                    case Action::Droite:        controles.Lacher(1);             break;
                    case Action::DescenteDouce: controles.descente.Relacher();   break;
                    default: break;
                }
            }
        };

        while (const std::optional evenement = app.fenetre.pollEvent()) {
            if (app.GererEvenement(*evenement)) continue;

            if (evenement->is<sf::Event::FocusLost>()) {
                // Ignoré si le focus est déjà revenu (ex. fenêtre recréée par F11)
                if (!app.fenetre.hasFocus()) pause = true;
                continue;
            }

            const auto* appui = evenement->getIf<sf::Event::KeyPressed>();
            const auto* relache = evenement->getIf<sf::Event::KeyReleased>();
            if (appui || relache) {
                const Touche touche = appui ? appui->code : relache->code;
                std::optional<Action> action = app.reglages.ActionDe(touches::CodeTouche(touche));
                // Échap met toujours en pause, sauf si le joueur l'a attribuée à autre chose
                if (!action && touche == Touche::Escape) action = Action::Pause;
                if (action) appliquer(*action, appui != nullptr);
                continue;
            }

            for (const manette::Entree& entree : app.traducteur.Traduire(*evenement))
                if (auto action = app.reglages.ActionDe(entree.code)) appliquer(*action, entree.appui);
        }
        if (!app.fenetre.isOpen()) break;

        if (pause || demandeAbandon) {
            const sf::Texture& scene = app.Capturer(dessiner);
            abandon = pause ? menu.Pause(scene) : menu.Confirmer(scene, Tr("Abandonner la partie ?", "Quit this game?"));
            if (!abandon && app.fenetre.isOpen()) reprendre();
            continue;
        }

        // Entrées appliquées avant la gravité, dans la même image
        anticiper(); // pièce apparue pendant les événements (chute directe, garde)
        for (int i = controles.horizontal.MettreAJour(dt); i > 0; i--)
            if (!jeu.Deplacer(controles.direction)) break;
        for (int i = controles.descente.MettreAJour(dt); i > 0; i--)
            if (!jeu.DescenteDouce()) break;
        jeu.MettreAJour(dt);
        anticiper(); // pièce apparue au verrouillage
        if (match) match->MettreAJour(jeu, dt); // avant ViderEvenements : lit les attaques de cette image
        if (fantome) fantome->Avancer(jeu.Temps());

        effets.Traiter(jeu.Evenements(), app.reglages);
        if (!recordAnnonce && jeu.Score() > record) {
            recordAnnonce = true;
            if (app.reglages.effets) effets.AnnoncerRecord();
        }
        jeu.ViderEvenements();
        effets.MettreAJour(dt);

        // Ascension : palier franchi, la partie attend le choix d'une carte
        if (jeu.ChoixEnAttente()) {
            const sf::Texture& scene = app.Capturer(dessiner);
            jeu.ChoisirCarte(menu.ChoisirCarte(scene, jeu.Ascension()));
            if (app.fenetre.isOpen()) reprendre();
            continue;
        }

        app.fenetre.clear(theme::FOND_BAS);
        dessiner(app.fenetre);
        app.Afficher();
    }

    // Classement, enregistré même si la fenêtre a été fermée en pleine partie.
    // Sprint : seulement s'il est terminé ; autres modes : dès qu'il y a des points.
    ResumePartie resume;
    resume.parametres = parametres;
    resume.perdu = jeu.Perdu();
    resume.objectifAtteint = jeu.ObjectifAtteint();
    resume.score = jeu.Score();
    resume.lignes = jeu.Lignes();
    resume.niveau = parametres.mode == Mode::Ascension ? jeu.Ascension().palier : jeu.Niveau();
    resume.temps = jeu.Temps();
    resume.stats = jeu.Stats();

    // Bilans cumulés : toute partie où une pièce a été posée, même quittée ; un Versus compte comme victoire ou
    // défaite seulement s'il est allé à son terme (pas quand on l'abandonne ou ferme la fenêtre)
    bilans.AjouterPartie(parametres.mode, jeu.Stats(), jeu.Lignes(), jeu.Temps());
    if (parametres.mode == Mode::Versus) {
        if (jeu.Fini()) bilans.AjouterVersus(parametres.niveauIA, jeu.ObjectifAtteint());
        resume.versus = bilans.Versus(parametres.niveauIA);
    }
    if (!bilans::Sauvegarder(cheminBilans, bilans))
        std::cerr << "Impossible d'enregistrer les bilans dans " << cheminBilans.string() << '\n';

    // Versus n'a pas de classement : seule la victoire compte
    const bool classable = parametres.mode == Mode::Versus ? false
                           : parametres.mode == Mode::Sprint ? jeu.ObjectifAtteint()
                                                              : jeu.Score() > 0;
    if (classable) {
        const EntreeClassement entree{jeu.Score(), jeu.Lignes(), static_cast<int>(std::lround(jeu.Temps() * 1000.f)),
                                      classements::DateActuelle()};
        resume.rang = classements.Ajouter(parametres.mode, entree);
        // Meilleure partie du mode gardée pour la course ; sans journal complet, elle ne serait pas rejouable
        if (course && jeu.Journal().complet && !replay::Conserver(cheminReplay, jeu.Journal(), entree))
            std::cerr << "Impossible d'enregistrer la partie dans " << cheminReplay.string() << '\n';
        if (resume.rang >= 0 && !classements::Sauvegarder(cheminClassements, classements))
            std::cerr << "Impossible d'enregistrer les classements dans " << cheminClassements.string() << '\n';
    }
    if (const EntreeClassement* meilleur = classements.Premier(parametres.mode)) resume.premier = *meilleur;

    if (!app.fenetre.isOpen()) return Menu::Choix::Quitter;

    std::function<void()> revoir;
    if (jeu.Journal().complet) {
        const Enregistrement* ia = match && match->JournalAdversaire().complet ? &match->JournalAdversaire() : nullptr;
        revoir = [&, ia] { RevoirPartie(app, menu, rendu, jeu.Journal(), ia); };
    }
    return menu.FinDePartie(app.Capturer(dessiner), resume, revoir);
}

// Disposition fixe de chaque joueur du duel (clavier partagé) : indépendante des touches réglées pour la partie solo
struct ToucheDuel {
    Touche touche;
    Action action;
};
constexpr std::array<ToucheDuel, 7> TOUCHES_DUEL_1 = {{
    {Touche::A, Action::Gauche}, {Touche::D, Action::Droite}, {Touche::S, Action::DescenteDouce},
    {Touche::Space, Action::ChuteRapide}, {Touche::W, Action::TournerHoraire}, {Touche::Q, Action::TournerAntiHoraire},
    {Touche::E, Action::Garder},
}};
constexpr std::array<ToucheDuel, 7> TOUCHES_DUEL_2 = {{
    {Touche::Left, Action::Gauche}, {Touche::Right, Action::Droite}, {Touche::Down, Action::DescenteDouce},
    {Touche::Enter, Action::ChuteRapide}, {Touche::Up, Action::TournerHoraire}, {Touche::RControl, Action::TournerAntiHoraire},
    {Touche::RShift, Action::Garder},
}};

// Duel local : deux plateaux côte à côte, chacun dessiné dans sa moitié de la fenêtre
Menu::Choix JouerDuel(Application& app, Menu& menu) {
    Duel duel(std::random_device{}());
    std::array<Rendu, 2> rendus = {Rendu(app.police), Rendu(app.police)};
    std::array<Effets, 2> effets = {Effets(app.police), Effets(app.police)};
    std::array<Controles, 2> controles = {Controles(app.reglages), Controles(app.reglages)};
    const std::array<const std::array<ToucheDuel, 7>*, 2> dispositions = {&TOUCHES_DUEL_1, &TOUCHES_DUEL_2};
    for (size_t i = 0; i < 2; i++) {
        rendus[i].DefinirTitre(std::format("{} {}", Tr("JOUEUR", "PLAYER"), i + 1));
        rendus[i].DefinirRecord(0);
        duel.Joueur(i).DefinirDelaiVerrouillage(static_cast<float>(app.reglages.verrouillageMs) / 1000.f);
    }
    sf::Clock horloge, animation;

    const auto dessiner = [&](sf::RenderTarget& cible) {
        DessinerDuel(cible, rendus, duel, animation.getElapsedTime().asSeconds(), app.reglages, effets, app.police);
    };

    const auto reprendre = [&] {
        for (Controles& c : controles) c = Controles(app.reglages);
        menu.CompteARebours(app.Capturer(dessiner));
        horloge.restart();
    };
    reprendre();

    while (duel.Resultat() == Duel::Issue::EnCours && app.fenetre.isOpen()) {
        const float dt = std::min(horloge.restart().asSeconds(), 0.25f);
        bool pause = false;

        const auto appliquer = [&](size_t i, Action action, bool appui) {
            Controles& c = controles[i];
            Jeu& jeu = duel.Joueur(i);
            c.tenues[static_cast<size_t>(action)] = appui;
            if (appui) {
                switch (action) {
                    case Action::Gauche:             c.Presser(-1);         break;
                    case Action::Droite:             c.Presser(1);          break;
                    case Action::DescenteDouce:      c.descente.Appuyer();  break;
                    case Action::ChuteRapide:        jeu.ChuteRapide();     break;
                    case Action::TournerHoraire:     jeu.Tourner(true);     break;
                    case Action::TournerAntiHoraire: jeu.Tourner(false);    break;
                    case Action::Garder:             jeu.Garder();          break;
                    default: break;
                }
            } else {
                switch (action) {
                    case Action::Gauche:        c.Lacher(-1);           break;
                    case Action::Droite:        c.Lacher(1);            break;
                    case Action::DescenteDouce: c.descente.Relacher();  break;
                    default: break;
                }
            }
        };

        while (const std::optional evenement = app.fenetre.pollEvent()) {
            if (app.GererEvenement(*evenement)) continue;
            if (evenement->is<sf::Event::FocusLost>()) {
                if (!app.fenetre.hasFocus()) pause = true;
                continue;
            }
            const auto* appui = evenement->getIf<sf::Event::KeyPressed>();
            const auto* relache = evenement->getIf<sf::Event::KeyReleased>();
            if (!appui && !relache) continue;
            const Touche touche = appui ? appui->code : relache->code;
            if (touche == Touche::Escape || touche == Touche::P) {
                pause = pause || appui;
                continue;
            }
            for (size_t i = 0; i < 2; i++)
                for (const ToucheDuel& t : *dispositions[i])
                    if (t.touche == touche) appliquer(i, t.action, appui != nullptr);
        }
        if (!app.fenetre.isOpen()) break;

        if (pause) {
            const bool abandon = menu.Pause(app.Capturer(dessiner));
            if (abandon) return Menu::Choix::MenuPrincipal;
            if (app.fenetre.isOpen()) reprendre();
            continue;
        }

        for (size_t i = 0; i < 2; i++) {
            Controles& c = controles[i];
            Jeu& jeu = duel.Joueur(i);
            for (int n = c.horizontal.MettreAJour(dt); n > 0; n--)
                if (!jeu.Deplacer(c.direction)) break;
            for (int n = c.descente.MettreAJour(dt); n > 0; n--)
                if (!jeu.DescenteDouce()) break;
        }
        duel.MettreAJour(dt);
        for (size_t i = 0; i < 2; i++) {
            effets[i].Traiter(duel.Joueur(i).Evenements(), app.reglages);
            duel.Joueur(i).ViderEvenements();
            effets[i].MettreAJour(dt);
        }

        app.fenetre.clear(theme::FOND_BAS);
        dessiner(app.fenetre);
        app.Afficher();
    }
    if (!app.fenetre.isOpen()) return Menu::Choix::Quitter;

    const int gagnant = duel.Resultat() == Duel::Issue::Joueur1 ? 1 : duel.Resultat() == Duel::Issue::Joueur2 ? 2 : 0;
    return menu.FinDuel(app.Capturer(dessiner), gagnant);
}

} // namespace

int main() {
#ifdef _WIN32
    // Retire le dossier courant de la recherche des DLL (détournement de DLL)
    SetDllDirectoryW(L"");
#endif

    Application app;
    if (!app.Initialiser()) {
#ifdef _WIN32
        // Sans console, le message écrit sur la sortie d'erreur serait invisible
        MessageBoxW(nullptr,
                    L"Police introuvable : le dossier asset doit se trouver à côté de Tetris.exe.\n"
                    L"Font not found: the asset folder must be next to Tetris.exe.",
                    L"Tetris", MB_OK | MB_ICONERROR);
#endif
        return EXIT_FAILURE;
    }

    const auto cheminClassements = classements::CheminFichier();
    Classements classements = classements::Charger(cheminClassements);
    const auto cheminBilans = bilans::CheminFichier();
    Bilans bilans = bilans::Charger(cheminBilans);

    // Reprise de l'ancien meilleur score (avant les classements) dans le top du Marathon
    if (classements.Table(Mode::Marathon).empty()) {
        const long long ancien = meilleur_score::Charger(meilleur_score::CheminFichier());
        if (ancien > 0) {
            classements.Ajouter(Mode::Marathon, {ancien, 0, 0, ""});
            classements::Sauvegarder(cheminClassements, classements);
        }
    }

    Menu menu(app);
    Rendu rendu(app.police);

    ParametresPartie parametres{app.reglages.mode, app.reglages.niveauDepart};
    bool afficherMenu = true;
    bool duelDemande = false; // le dernier choix du menu : un duel local plutôt qu'une partie solo
    while (app.fenetre.isOpen()) {
        if (afficherMenu) {
            const Menu::Choix depart = menu.Principal(classements, bilans, parametres);
            if (depart == Menu::Choix::Quitter) break;
            duelDemande = depart == Menu::Choix::Duel;
        }

        const Menu::Choix choix = duelDemande ? JouerDuel(app, menu)
                                              : JouerPartie(app, menu, rendu, classements, cheminClassements, bilans, cheminBilans, parametres);
        if (choix == Menu::Choix::Quitter) break;
        afficherMenu = (choix == Menu::Choix::MenuPrincipal);
        if (choix == Menu::Choix::Duel) duelDemande = true; // revanche
        else if (choix == Menu::Choix::Jouer) duelDemande = false;
    }
    return EXIT_SUCCESS;
}
