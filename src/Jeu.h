#pragma once

#include "Cartes.h"
#include "Constantes.h"
#include "Mode.h"
#include "Piece.h"
#include "Sac.h"

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <vector>

// T-spin reconnu au verrouillage d'un T tourné en dernier (règle des trois coins)
enum class TSpin : std::uint8_t { Aucun, Mini, Complet };

// Ce qui vient de se passer, pour les effets et le son. Taille fixe : pas d'allocation en jeu.
struct EvenementJeu {
    enum class Type {
        ChuteRapide,
        Verrouillage,
        Lignes,
        Niveau,
        Nettoyage,   // Zen : pile vidée
        Deplacement, // déplacement réussi
        Rotation,    // rotation réussie
        Garde,
        Dechets,     // des déchets viennent de monter (nbLignes)
        Palier,      // Ascension : nouveau palier (niveau)
        Filet,       // Ascension : le filet vient de sauver la partie
    };

    Type type;
    Cases cases{};   // ChuteRapide, Verrouillage, Lignes : cases de la pièce posée
    int couleur = 0; // n° de tuile de la pièce
    int distance = 0; // ChuteRapide : lignes parcourues

    int nbLignes = 0;                                                   // Lignes (0 : T-spin sans ligne)
    std::array<int, 4> lignes{};                                        // indices avant effacement
    std::array<std::array<int, cst::LARGEUR>, 4> contenu{};             // tuiles des lignes effacées
    long long points = 0;                                               // points gagnés par ce verrouillage
    TSpin tspin = TSpin::Aucun;
    bool dosADos = false; // back-to-back : deuxième effacement difficile d'affilée (Tetris, T-spin)
    bool parfait = false; // perfect clear : plus aucun bloc sur le plateau
    int attaque = 0;      // lignes de déchets envoyées, après annulation de celles en attente

    int niveau = 0; // Niveau, Palier : nouvelle valeur
};

struct Statistiques {
    int pieces = 0;
    std::array<int, 4> lignesParType{}; // simples, doubles, triples, Tetris
    int comboMax = 0;
    int lignesEnvoyees = 0; // déchets envoyés à l'adversaire
};

// Une entrée du journal de partie : chaque appel qui modifie le jeu, dans l'ordre.
// Rejoué sur un Jeu de même graine et mêmes paramètres, il reproduit la partie à l'identique.
struct Commande {
    enum class Type : std::uint8_t {
        Deplacer,
        DescenteDouce,
        ChuteRapide,
        Tourner,
        Garder,
        Temps,
        DelaiVerrouillage,
        Dechets,
        Victoire,
        ChoisirCarte,
    };
    Type type;
    std::int8_t argument = 0; // Deplacer : direction ; Tourner : 1 horaire, 0 anti-horaire ;
                              // Dechets : nombre de lignes ; ChoisirCarte : indice
    float valeur = 0.f;       // Temps : dt ; DelaiVerrouillage : secondes ; Dechets : colonne du trou
};

struct Enregistrement {
    unsigned graine = 0;
    ParametresPartie parametres;
    std::vector<Commande> commandes;
    bool complet = true; // faux si la partie a dépassé la taille maximale du journal
};

// Nombre de prochaines pièces connues à l'avance (et affichées)
inline constexpr std::size_t NB_SUIVANTES = 5;

// Mode Ascension : avancement et effets des cartes choisies
struct EtatAscension {
    int palier = 1;
    int lignesPalier = 0; // lignes faites dans le palier en cours
    std::array<int, NB_CARTES> cartes{}; // exemplaires choisis de chaque carte
    std::array<Carte, CARTES_PROPOSEES> proposees{};
    bool choixEnAttente = false; // palier franchi : la partie attend ChoisirCarte
    int filets = 0;              // filets encore disponibles
    int pourcentScore = 100;     // multiplicateur de score des pactes
    int decalageGravite = 0;     // ajouté au niveau pour calculer la gravité
    float chronoVertige = 0.f;
    float chronoRangees = 0.f;

    int Exemplaires(Carte c) const { return cartes[static_cast<size_t>(c)]; }
    bool A(Carte c) const { return Exemplaires(c) > 0; }
    int ObjectifPalier() const { return cst::LIGNES_PALIER_BASE + palier; }
};

// Règles du jeu, sans rendu ni SFML.
// La grille ne contient que les blocs posés : la pièce active est gardée à part.
class Jeu {
public:
    // 0 = case vide, sinon n° de tuile
    using Grille = std::array<std::array<int, cst::LARGEUR>, cst::HAUTEUR>;

    explicit Jeu(unsigned graineInitiale = std::random_device{}(), const Grille& depart = {},
                 ParametresPartie parametresPartie = {});
    Jeu(unsigned graineInitiale, ParametresPartie parametresPartie) : Jeu(graineInitiale, {}, parametresPartie) {}

    // Actions du joueur (renvoient true si la pièce a bougé)
    bool Deplacer(int dx);
    bool DescenteDouce();
    void ChuteRapide();
    bool Tourner(bool horaire);
    void Garder();

    // Fait avancer le temps : gravité, verrouillage et expiration du combo
    void MettreAJour(float dt);

    // Versus : `nombre` lignes de déchets attendent, et montent au prochain verrouillage qui n'efface rien.
    // Le trou est dans `colonne`, choisie par l'appelant : aucun hasard ici hors de Sac.
    void RecevoirDechets(int nombre, int colonne);
    // Versus : l'adversaire a perdu
    void DeclarerVictoire();
    // Ascension : garde l'une des cartes proposées et passe au palier suivant
    void ChoisirCarte(int indice);

    // Temps pendant lequel la pièce posée peut encore bouger avant d'être verrouillée
    void DefinirDelaiVerrouillage(float secondes);

    // Journal de la partie, pour la revoir ensuite (désactivé par défaut)
    void ActiverEnregistrement();
    const Enregistrement& Journal() const { return journal; }
    // Rejoue une commande d'un journal
    void Rejouer(const Commande& commande);

    // Événements depuis le dernier ViderEvenements() (les plus anciens sont oubliés au-delà de 32)
    std::span<const EvenementJeu> Evenements() const { return evenements; }
    void ViderEvenements() { evenements.clear(); }

    const Grille& Plateau() const { return grille; }
    Cases CasesPiece() const;
    Cases CasesFantome() const;
    TypePiece PieceActive() const { return active.type; }
    // Position de la boîte de rotation, et numéro qui change à chaque nouvelle pièce (animation du rendu)
    int PieceX() const { return active.x; }
    int PieceY() const { return active.y; }
    int NumeroPiece() const { return numeroPiece; }
    // File des prochaines pièces, la plus proche en premier
    std::span<const TypePiece, NB_SUIVANTES> Suivantes() const { return suivantes; }
    TypePiece PieceSuivante() const { return suivantes.front(); }
    // Pièces visibles dans la file : moins de NB_SUIVANTES sous l'effet d'un pacte
    std::size_t SuivantesVisibles() const;
    std::optional<TypePiece> PieceGardee() const { return garde; }
    std::optional<TypePiece> PieceGardeeSeconde() const { return gardeSeconde; } // Double réserve
    bool GardeUtilisee() const { return gardeUtilisee; }

    long long Score() const { return score; }
    int Niveau() const { return niveau; }
    int Lignes() const { return lignes; }
    int Combo() const { return combo; }
    float ComboRestant() const { return comboRestant; }
    float IntervalleGravite() const;
    // 0 = pièce libre, 1 = sur le point d'être verrouillée
    float ProgressionVerrouillage() const;
    bool Perdu() const { return perdu; }
    bool ObjectifAtteint() const { return objectifAtteint; } // Sprint terminé, Ultra écoulé
    bool Fini() const { return perdu || objectifAtteint; }

    int DechetsEnAttente() const { return dechetsEnAttente; }
    const EtatAscension& Ascension() const { return ascension; }
    bool ChoixEnAttente() const { return ascension.choixEnAttente; }
    bool PieceFantomeMasquee() const { return ascension.A(Carte::SansOmbre); }
    // Vertige : 0 = plateau à l'endroit, 1 = à l'envers, entre les deux pendant la bascule
    float Retournement() const;
    // Vertige : secondes avant le prochain retournement, 0 s'il n'y en a pas ou s'il est en cours
    float AvantRetournement() const;

    const ParametresPartie& Parametres() const { return parametres; }
    float Temps() const { return temps; } // durée de jeu, pauses exclues
    float TempsRestant() const;           // Ultra uniquement
    const Statistiques& Stats() const { return stats; }

private:
    struct EtatPiece {
        TypePiece type;
        int rotation;
        int x, y; // position de la boîte de rotation
    };

    Grille grille;
    ParametresPartie parametres;
    unsigned graine;
    Sac sac;
    EtatPiece active{};
    std::array<TypePiece, NB_SUIVANTES> suivantes{};
    std::optional<TypePiece> garde;
    std::optional<TypePiece> gardeSeconde;
    bool gardeUtilisee = false;

    long long score = 0;
    int numeroPiece = 0;
    int niveau = 0;
    int lignes = 0;
    int combo = 0;
    float comboRestant = 0.f;
    float chronoGravite = 0.f;
    bool perdu = false;
    bool objectifAtteint = false;
    float temps = 0.f;
    Statistiques stats;
    int dechetsEnAttente = 0;
    int colonneDechets = 0;
    EtatAscension ascension;

    // Journal borné (~16 Mo) : au-delà, la partie ne peut simplement pas être revue
    static constexpr size_t JOURNAL_MAX = 2'000'000;
    bool enregistrer = false;
    Enregistrement journal;
    void Noter(Commande::Type type, int argument = 0, float valeur = 0.f);

    // T-spin : la dernière action réussie de la pièce est une rotation, avec ce n° d'essai SRS (0 à 4)
    bool derniereRotation = false;
    int dernierDecalage = 0;
    // Le dernier effacement était difficile (Tetris ou T-spin) : le prochain difficile vaut 1,5 fois plus
    bool dosADosActif = false;

    // Verrouillage différé : chaque mouvement réussi au sol relance le délai, dans une limite
    // de REINITIALISATIONS_MAX (remise à zéro si la pièce atteint une ligne plus basse)
    static constexpr int REINITIALISATIONS_MAX = 15;
    float delaiVerrouillage = 0.5f;
    float chronoVerrouillage = 0.f;
    int reinitialisations = 0;
    int ligneLaPlusBasse = 0;

    std::vector<EvenementJeu> evenements;

    void Signaler(const EvenementJeu& evenement);
    void AjouterScore(long long points);
    // Partie finie, ou suspendue au choix d'une carte : ni action ni temps qui passe
    bool Inactif() const { return Fini() || ascension.choixEnAttente; }
    float DelaiEffectif() const;
    // Cellule d'une case dont les coordonnées ont été vérifiées
    int& Cellule(Case c) { return grille[static_cast<size_t>(c.y)][static_cast<size_t>(c.x)]; }
    int Cellule(Case c) const { return grille[static_cast<size_t>(c.y)][static_cast<size_t>(c.x)]; }
    static Cases Placer(const EtatPiece& piece);
    bool Libre(const Cases& cases) const;
    bool AuSol() const;
    void ApresMouvement();
    void Apparaitre(TypePiece type);
    TypePiece Avancer(); // retire la prochaine pièce de la file et la complète
    void Verrouiller();
    TSpin DetecterTSpin() const;
    int EffacerLignes();
    void MonterDechets();
    bool UtiliserFilet();
    void AvancerCartes(float dt);
    void ProposerCartes();
    // Points, lignes, niveau et combo d'un verrouillage qui efface `nombre` lignes ou réussit un T-spin
    void Marquer(int nombre, TSpin tspin, EvenementJeu& evenement);
};
