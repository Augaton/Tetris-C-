#include "Menu.h"

#include "Constantes.h"
#include "Decor.h"
#include "Formes.h"
#include "Palette.h"
#include "Texte.h"
#include "Touches.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Touche = sf::Keyboard::Key;

// Flou gaussien séparable : une passe horizontale puis une verticale,
// 11 lectures par pixel par passe au lieu de 121 (ou 625) pour un flou 2D direct
constexpr std::string_view SHADER_FLOU = R"(
uniform sampler2D texture;
uniform vec2 direction; // taille d'un pixel dans la direction du flou

void main() {
    vec2 uv = gl_TexCoord[0].xy;
    vec4 couleur = vec4(0.0);
    float total = 0.0;
    for (int i = -5; i <= 5; i++) {
        float x = float(i);
        float poids = exp(-(x * x) / 12.5); // sigma = 2,5
        couleur += texture2D(texture, uv + direction * x) * poids;
        total += poids;
    }
    gl_FragColor = couleur / total;
})";

// Le flou est calculé à cette largeur au plus : son coût ne dépend plus de la résolution de l'écran
constexpr float LARGEUR_FLOU = static_cast<float>(cst::FENETRE_LARGEUR);

// Ne recrée la texture que si sa taille change
bool Dimensionner(sf::RenderTexture& texture, sf::Vector2u taille) {
    if (texture.getSize() == taille) return true;
    if (!texture.resize(taille)) return false;
    texture.setSmooth(true);
    return true;
}

constexpr float CENTRE_X = static_cast<float>(cst::FENETRE_LARGEUR) / 2.f;
constexpr float CENTRE_Y = static_cast<float>(cst::FENETRE_HAUTEUR) / 2.f;
constexpr sf::Color JAUNE = theme::OR;
constexpr sf::Color GRIS = theme::DISCRET;

sf::Color Attenuer(sf::Color couleur, float facteur) {
    couleur.a = static_cast<std::uint8_t>(static_cast<float>(couleur.a) * std::clamp(facteur, 0.f, 1.f));
    return couleur;
}

// Carte : fond sombre et fin liseré clair, comme les encadrés de l'écran de jeu
void AjouterCarte(sf::VertexArray& sommets, sf::FloatRect zone, float opacite = 1.f) {
    formes::AjouterRectangleArrondi(sommets, zone, 14.f, Attenuer(theme::PANNEAU, opacite));
    formes::AjouterContourArrondi(sommets, zone, 14.f, 1.f, Attenuer(theme::BORD, opacite));
}

unsigned Taille(unsigned taille, float facteur) {
    return static_cast<unsigned>(std::lround(static_cast<float>(taille) * facteur));
}

struct StyleListe {
    bool majuscules = false; // boutons (menus principaux) ou phrases (réglages)
    bool panneau = true;
};

// Liste de boutons au style Tetris minimal : panneau sombre arrondi, surlignage qui glisse d'une
// entrée à l'autre avec un mini-bloc de couleur, fondu à l'ouverture.
// Flèches haut/bas pour choisir, Entrée/Espace/clic pour valider ; flèches gauche/droite,
// clic droit ou molette pour modifier une valeur.
// Chaque ligne garde son propre texte : la mise en page n'est refaite que si elle change.
class Liste {
public:
    struct Resultat {
        int activee = -1; // entrée validée
        int delta = 0;    // modification demandée sur l'entrée sélectionnée
    };
    Liste(Application& application, float hautListe, float ecart, unsigned tailleTexte, float largeurMax = 560.f,
          StyleListe apparence = {})
        : app(application), haut(hautListe), espacement(ecart), taille(tailleTexte), largeur(largeurMax), style(apparence) {
        formes.resize(1000);
        formes.clear();
    }

    void Definir(std::vector<sf::String> nouvelles) {
        // Les textes ont besoin de la police : les lignes ajoutées sont construites avec elle
        if (lignes.size() != nouvelles.size()) lignes.resize(nouvelles.size(), Ligne(app.police));
        for (size_t i = 0; i < nouvelles.size(); i++) {
            const sf::String chaine = style.majuscules ? Majuscules(nouvelles[i]) : nouvelles[i];
            if (chaine != lignes[i].chaine) {
                lignes[i].chaine = chaine;
                lignes[i].echelle = 0.f; // à remettre en page
            }
        }
        if (!lignes.empty()) selection = std::clamp(selection, 0, static_cast<int>(lignes.size()) - 1);
    }
    int Selection() const { return selection; }
    void Selectionner(int indice) { selection = indice; }

    // Vrai tant que le fondu d'ouverture ou le glissement du surlignage n'est pas terminé
    bool EnAnimation() const {
        return apparition < 1.f || (ySurlignage >= 0.f && std::abs(ySurlignage - Centre(selection).y) > 0.3f);
    }

    Resultat Traiter(const sf::Event& e) {
        const int n = static_cast<int>(lignes.size());
        if (n == 0) return {};

        if (const auto* touche = e.getIf<sf::Event::KeyPressed>()) {
            switch (touche->code) {
                case Touche::Up:    selection = (selection + n - 1) % n; break;
                case Touche::Down:  selection = (selection + 1) % n;     break;
                case Touche::Enter:
                case Touche::Space: return {selection, 0};
                case Touche::Left:  return {-1, -1};
                case Touche::Right: return {-1, 1};
                default: break;
            }
        } else if (const auto* souris = e.getIf<sf::Event::MouseMoved>()) {
            const int ligne = LigneSous(souris->position);
            if (ligne >= 0) selection = ligne;
        } else if (const auto* clic = e.getIf<sf::Event::MouseButtonPressed>()) {
            const int ligne = LigneSous(clic->position);
            if (ligne < 0) return {};
            selection = ligne;
            if (clic->button == sf::Mouse::Button::Left) return {ligne, 0};
            if (clic->button == sf::Mouse::Button::Right) return {-1, -1};
        } else if (const auto* molette = e.getIf<sf::Event::MouseWheelScrolled>()) {
            const int ligne = LigneSous(molette->position);
            if (ligne < 0 || molette->delta == 0.f) return {};
            selection = ligne;
            return {-1, molette->delta > 0.f ? 1 : -1};
        }
        return {};
    }

    void Dessiner() {
        if (lignes.empty()) return;
        const float dt = std::min(horloge.restart().asSeconds(), 0.05f);
        const float echelle = app.Echelle();
        const unsigned tailleTexte = Taille(taille, app.FacteurTexte());

        // Mise en page des textes qui ont changé (chaîne, échelle ou taille)
        float largeurMax = 0.f;
        for (Ligne& l : lignes) {
            if (l.echelle != echelle || l.taille != tailleTexte) {
                l.echelle = echelle;
                l.taille = tailleTexte;
                l.texte.setStyle(sf::Text::Bold);
                l.texte.setLetterSpacing(style.majuscules ? 1.6f : 1.f);
                l.texte.setString(l.chaine);
                PlacerTexte(l.texte, tailleTexte, {0.f, 0.f}, echelle);
                const float largeurLigne = l.texte.getGlobalBounds().size.x;
                // Place réservée de chaque côté pour le mini-bloc du surlignage
                if (largeurLigne > largeur - 110.f)
                    PlacerTexte(l.texte, tailleTexte, {0.f, 0.f}, echelle, (largeur - 110.f) / largeurLigne);
                l.echelleBase = l.texte.getScale().x;
                l.largeur = l.texte.getGlobalBounds().size.x;
            }
            largeurMax = std::max(largeurMax, l.largeur);
        }

        // Ouverture : fondu et léger glissement vers le haut (courbe « ease-out »)
        apparition = std::min(1.f, apparition + dt / 0.2f);
        const float a = 1.f - std::pow(1.f - apparition, 3.f);
        const float glissement = (1.f - a) * 14.f;

        // Le surlignage rattrape l'entrée choisie
        const float cible = Centre(selection).y;
        if (ySurlignage < 0.f) ySurlignage = cible;
        else ySurlignage += (cible - ySurlignage) * (1.f - std::exp(-20.f * dt));

        const float largeurPanneau = std::clamp(largeurMax + 110.f, 260.f, largeur);
        const float gauche = CENTRE_X - largeurPanneau / 2.f;
        const bool daltonien = app.reglages.daltonien;
        const int couleurTuile = selection % 7 + 1;
        const sf::Color accent = palette::Tuile(couleurTuile, daltonien);

        formes.clear();
        if (style.panneau) {
            const float hauteurPanneau = espacement * static_cast<float>(lignes.size()) + 20.f;
            AjouterCarte(formes, {{gauche, haut - espacement / 2.f - 10.f + glissement}, {largeurPanneau, hauteurPanneau}}, a);
        }
        const float hauteurBarre = espacement - 8.f;
        const sf::FloatRect barre({gauche + 8.f, ySurlignage - hauteurBarre / 2.f + glissement}, {largeurPanneau - 16.f, hauteurBarre});
        formes::AjouterRectangleArrondi(formes, barre, hauteurBarre / 2.f,
                                        sf::Color(accent.r, accent.g, accent.b, static_cast<std::uint8_t>(48.f * a)));

        // Mini-bloc de la couleur de l'entrée choisie
        const float cote = std::min(14.f, hauteurBarre - 8.f);
        formes::AjouterMino(formes, {{barre.position.x + hauteurBarre / 2.f - cote / 2.f + 2.f, ySurlignage - cote / 2.f + glissement}, {cote, cote}},
                            accent, sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * a)));
        app.cible->draw(formes);

        for (size_t i = 0; i < lignes.size(); i++) {
            Ligne& l = lignes[i];
            const bool choisie = static_cast<int>(i) == selection;
            const auto alpha = static_cast<std::uint8_t>(255.f * a);
            l.texte.setFillColor(choisie ? sf::Color(255, 255, 255, alpha) : sf::Color(165, 165, 165, alpha));
            const float zoom = choisie ? 1.04f : 1.f;
            l.texte.setScale({l.echelleBase * zoom, l.echelleBase * zoom});
            l.texte.setPosition({CENTRE_X, Centre(static_cast<int>(i)).y + glissement});
            app.cible->draw(l.texte);
        }
    }

private:
    struct Ligne {
        explicit Ligne(const sf::Font& police) : texte(police) {}
        sf::Text texte;
        sf::String chaine;
        float echelle = 0.f;
        unsigned taille = 0;
        float echelleBase = 1.f;
        float largeur = 0.f;
    };

    Application& app;
    float haut, espacement;
    unsigned taille;
    float largeur;
    StyleListe style;
    std::vector<Ligne> lignes;
    int selection = 0;
    float ySurlignage = -1.f; // position affichée du surlignage
    float apparition = 0.f;   // 0 → 1 à l'ouverture
    sf::Clock horloge;
    sf::VertexArray formes{sf::PrimitiveType::Triangles};

    sf::Vector2f Centre(int i) const { return {CENTRE_X, haut + espacement * static_cast<float>(i)}; }

    int LigneSous(sf::Vector2i pixel) const {
        const sf::Vector2f p = app.fenetre.mapPixelToCoords(pixel);
        if (std::abs(p.x - CENTRE_X) > largeur / 2.f) return -1;
        for (size_t i = 0; i < lignes.size(); i++)
            if (std::abs(p.y - Centre(static_cast<int>(i)).y) <= espacement / 2.f) return static_cast<int>(i);
        return -1;
    }
};

// Touche appuyée par cet événement, Unknown si ce n'est pas un appui de touche
Touche Appui(const sf::Event& e) {
    const auto* touche = e.getIf<sf::Event::KeyPressed>();
    return touche ? touche->code : Touche::Unknown;
}

bool Echap(const sf::Event& e) {
    return Appui(e) == Touche::Escape;
}

void Ajuster(int& valeur, const Bornes& bornes, int delta, bool boucler) {
    int nouvelle = valeur + delta * bornes.pas;
    if (boucler && nouvelle > bornes.max) nouvelle = bornes.min;
    valeur = bornes.Limiter(nouvelle);
}

sf::String Duree(int ms, const char* siZeroFr, const char* siZeroEn) {
    return ms == 0 ? TrU(siZeroFr, siZeroEn) : Utf8(std::format("{} ms", ms));
}

// Limites proposées pour les images par seconde (0 = automatique)
constexpr std::array LIMITES_IMAGES = {0, 60, 75, 120, 144, 165, 240, 360};

int LimiteVoisine(int valeur, int delta, bool boucler) {
    const int nombre = static_cast<int>(LIMITES_IMAGES.size());
    int indice = 0;
    for (int i = 0; i < nombre; i++)
        if (LIMITES_IMAGES[static_cast<size_t>(i)] <= valeur) indice = i; // valeur saisie à la main : la plus proche en dessous
    indice += delta;
    if (boucler) indice = (indice + nombre) % nombre;
    return LIMITES_IMAGES[static_cast<size_t>(std::clamp(indice, 0, nombre - 1))];
}

sf::String OuiNon(bool valeur) {
    return valeur ? TrU("Oui", "On") : TrU("Non", "Off");
}

// Couleur associée à chaque mode : Marathon cyan, Sprint vert, Ultra orange, Zen violet, Ascension jaune, Versus rouge
sf::Color CouleurMode(Mode m, bool daltonien) {
    constexpr std::array<int, NB_MODES> TUILES = {5, 3, 6, 1, 4, 2};
    return palette::Tuile(TUILES[static_cast<size_t>(m)], daltonien);
}

sf::String NomMode(Mode m) {
    switch (m) {
        case Mode::Marathon: return Utf8("Marathon");
        case Mode::Sprint:   return Utf8("Sprint");
        case Mode::Ultra:    return Utf8("Ultra");
        case Mode::Zen:      return Utf8("Zen");
        case Mode::Ascension: return Utf8("Ascension");
        case Mode::Versus:   return Utf8("Versus");
    }
    return {};
}

sf::String NomCarte(Carte c) {
    switch (c) {
        case Carte::Frein:          return TrU("Frein", "Brake");
        case Carte::Filet:          return TrU("Filet", "Safety net");
        case Carte::DoubleReserve:  return TrU("Double réserve", "Double hold");
        case Carte::SacBeni:        return TrU("Sac béni", "Blessed bag");
        case Carte::Sursis:         return TrU("Sursis", "Reprieve");
        case Carte::Brouillard:     return TrU("Brouillard", "Fog");
        case Carte::SansOmbre:      return TrU("Sans ombre", "No shadow");
        case Carte::Vertige:        return TrU("Vertige", "Vertigo");
        case Carte::RangeesPiegees: return TrU("Rangées piégées", "Trapped rows");
        case Carte::Surregime:      return TrU("Surrégime", "Overdrive");
    }
    return {};
}

sf::String DescriptionCarte(Carte c) {
    switch (c) {
        case Carte::Frein:
            return TrU("Gravité de 3 niveaux plus lente.", "Gravity 3 levels slower.");
        case Carte::Filet:
            return TrU("Une fois : au lieu de perdre, la moitié haute du plateau est balayée.",
                       "Once: instead of losing, the top half of the board is swept away.");
        case Carte::DoubleReserve:
            return TrU("Deux emplacements de réserve.", "Two hold slots.");
        case Carte::SacBeni:
            return TrU("Une barre de plus dans chaque sac.", "One more I piece in every bag.");
        case Carte::Sursis:
            return TrU("Délai de verrouillage augmenté de moitié.", "Lock delay increased by half.");
        case Carte::Brouillard:
            return TrU("Seulement 2 pièces visibles dans la file.", "Only 2 upcoming pieces are visible.");
        case Carte::SansOmbre:
            return TrU("Plus de pièce fantôme.", "No more ghost piece.");
        case Carte::Vertige:
            return TrU("Le plateau se retourne par moments (prévenu 3 s avant).",
                       "The board flips upside down at times (warned 3 s ahead).");
        case Carte::RangeesPiegees:
            return TrU("Une rangée de déchets monte à intervalles réguliers.",
                       "A row of garbage rises at regular intervals.");
        case Carte::Surregime:
            return TrU("Gravité de 3 niveaux plus rapide.", "Gravity 3 levels faster.");
    }
    return {};
}

// Valeur qui classe une partie : temps en Sprint, score ailleurs
std::string ValeurClassee(Mode m, const EntreeClassement& e) {
    return m == Mode::Sprint ? FormaterTemps(static_cast<float>(e.tempsMs) / 1000.f) : FormaterNombre(e.score);
}

sf::String TexteRecord(Mode m, const EntreeClassement* premier) {
    if (!premier) return TrU("Pas encore de record", "No record yet");
    return (m == Mode::Sprint ? TrU("Meilleur temps : ", "Best time: ") : TrU("Record : ", "Best score: ")) +
           Utf8(ValeurClassee(m, *premier));
}

std::string Decimal(float valeur) {
    std::string texte = std::format("{:.2f}", valeur);
    if (LangueActuelle() == Langue::Francais) std::ranges::replace(texte, '.', ',');
    return texte;
}

} // namespace

Menu::Menu(Application& application) : app(application) {
    texte.setStyle(sf::Text::Bold);

    // Sans shader (GPU non compatible) on affiche le fond sans flou au lieu de planter
    shaderOk = sf::Shader::isAvailable() && blurShader.loadFromMemory(SHADER_FLOU, sf::Shader::Type::Fragment);
    if (!shaderOk) std::cerr << "Shader de flou indisponible\n";
}

std::optional<sf::Event> Menu::Lire() {
    while (std::optional evenement = app.fenetre.pollEvent()) {
        // La déconnexion passe aussi par le traducteur : il oublie les axes tenus de cette manette
        const bool deManette = evenement->is<sf::Event::JoystickButtonPressed>() ||
                               evenement->is<sf::Event::JoystickButtonReleased>() ||
                               evenement->is<sf::Event::JoystickMoved>() ||
                               evenement->is<sf::Event::JoystickDisconnected>();
        if (!deManette || !traduireManette) return evenement;

        for (const manette::Entree& entree : app.traducteur.Traduire(*evenement))
            if (auto touche = manette::VersClavier(entree)) return touche;
        // Événement de manette sans effet dans les menus (bruit des sticks) : ignoré, sans redessiner
    }
    return std::nullopt;
}

// Écran immobile déjà affiché : au lieu de le redessiner à chaque image, on attend le prochain
// événement par petites siestes (processeur et GPU quasi au repos), avec un rafraîchissement
// de sécurité chaque seconde.
std::optional<sf::Event> Menu::ProchainEvenement(bool& aJour, bool anime) {
    if (auto evenement = Lire()) {
        aJour = false;
        return evenement;
    }
    if (!aJour || anime) return std::nullopt;

    while (app.fenetre.isOpen()) {
        sf::sleep(sf::milliseconds(8));
        if (auto evenement = Lire()) {
            aJour = false;
            return evenement;
        }
        if (horlogeRepos.getElapsedTime() >= sf::seconds(1.f)) break;
    }
    aJour = false;
    return std::nullopt;
}

void Menu::AfficherImage(bool& aJour) {
    app.Afficher();
    aJour = true;
    horlogeRepos.restart();
}

void Menu::DessinerTexte(const sf::String& chaine, unsigned taille, float y, sf::Color couleur) {
    DessinerTexte(chaine, taille, {CENTRE_X, y}, couleur, app.ZoneVisible().size.x - 20.f);
}

void Menu::DessinerTexte(const sf::String& chaine, unsigned taille, sf::Vector2f centre, sf::Color couleur,
                         float largeurMax) {
    texte.setString(chaine);
    texte.setFillColor(couleur);
    PlacerTexteBorne(texte, Taille(taille, app.FacteurTexte()), centre, app.Echelle(), largeurMax);
    app.cible->draw(texte);
}

// Calcule le flou une seule fois par ouverture de menu, en basse résolution
void Menu::PreparerFlou(const sf::Texture& scene) {
    const sf::Vector2u source = scene.getSize();
    if (source.x == 0 || source.y == 0) return;

    const float reduction = std::min(1.f, LARGEUR_FLOU / static_cast<float>(source.x));
    const sf::Vector2u taille(std::max(1u, static_cast<unsigned>(static_cast<float>(source.x) * reduction)),
                              std::max(1u, static_cast<unsigned>(static_cast<float>(source.y) * reduction)));
    if (!Dimensionner(flouReduit, taille) || !Dimensionner(flouIntermediaire, taille) ||
        !Dimensionner(fondFlou, taille))
        return;

    sf::Sprite reduit(scene);
    reduit.setScale(sf::Vector2f(taille).componentWiseDiv(sf::Vector2f(source)));
    flouReduit.clear();
    flouReduit.draw(reduit);
    flouReduit.display();

    fondFlou.clear();
    if (!shaderOk) {
        fondFlou.draw(sf::Sprite(flouReduit.getTexture()));
        fondFlou.display();
        return;
    }

    blurShader.setUniform("texture", sf::Shader::CurrentTexture);
    blurShader.setUniform("direction", sf::Vector2f(1.f / static_cast<float>(taille.x), 0.f));
    flouIntermediaire.clear();
    flouIntermediaire.draw(sf::Sprite(flouReduit.getTexture()), &blurShader);
    flouIntermediaire.display();

    blurShader.setUniform("direction", sf::Vector2f(0.f, 1.f / static_cast<float>(taille.y)));
    fondFlou.draw(sf::Sprite(flouIntermediaire.getTexture()), &blurShader);
    fondFlou.display();
}

// Titre : majuscules espacées, souligné par quatre mini-tuiles aux couleurs des pièces
void Menu::DessinerTitre(const sf::String& chaine, float y) {
    texte.setLetterSpacing(2.5f);
    DessinerTexte(Majuscules(chaine), 32, y);
    texte.setLetterSpacing(1.f);

    formes.clear();
    constexpr std::array couleurs = {5, 4, 1, 3}; // cyan, jaune, violet, vert
    constexpr float cote = 7.f, pas = 11.f;
    for (size_t i = 0; i < couleurs.size(); i++) {
        const sf::Color c = palette::Tuile(couleurs[i], app.reglages.daltonien);
        const float x = CENTRE_X - 2.f * pas + pas * static_cast<float>(i) + (pas - cote) / 2.f;
        formes::AjouterRectangleArrondi(formes, {{x, y + 24.f}, {cote, cote}}, 1.5f, c);
    }
    app.cible->draw(formes);
}

// Capture floutée de la partie assombrie d'un voile, pour que les menus restent lisibles par-dessus
void Menu::DessinerFondFlou() {
    DessinerDansZone(fondFlou.getTexture());
    const sf::FloatRect zone = app.ZoneVisible();
    sf::RectangleShape voile(zone.size);
    voile.setPosition(zone.position);
    voile.setFillColor(sf::Color(0, 0, 0, 140));
    app.cible->draw(voile);
}

// Les captures couvrent toute la fenêtre : on les étire sur la zone visible actuelle
void Menu::DessinerDansZone(const sf::Texture& texture) {
    if (texture.getSize().x == 0 || texture.getSize().y == 0) return;
    const sf::FloatRect zone = app.ZoneVisible();
    sf::Sprite sprite(texture);
    sprite.setPosition(zone.position);
    sprite.setScale(zone.size.componentWiseDiv(sf::Vector2f(texture.getSize())));
    app.cible->draw(sprite);
}

// ---------------------------------------------------------------------------------------------
// Menu principal
// ---------------------------------------------------------------------------------------------

Menu::Choix Menu::Principal(const Classements& classements, const Bilans& bilans, ParametresPartie& parametres) {
    Liste liste(app, 222.f, 36.f, 22, 420.f, {true});

    // Fond animé (tétrominos qui tombent), partagé avec les sous-menus
    Decor decor;
    sf::Clock horlogeFond;
    const Fond fond{[&] {
        const float dt = std::min(horlogeFond.restart().asSeconds(), 0.1f); // pas de saut après une pause
        decor.DessinerFond(*app.cible, app.ZoneVisible(), dt, app.reglages.daltonien);
    }, true};

    const auto remplir = [&] {
        // Reconstruit chaque image : la langue peut changer depuis les options
        liste.Definir({TrU("Jouer !", "Play!"), TrU("Duel local", "Local duel"), TrU("Classements", "Leaderboards"), TrU("Statistiques", "Statistics"),
                       TrU("Options", "Options"), TrU("Commandes", "Controls"), TrU("Quitter", "Quit")});
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = Lire()) {
            if (app.GererEvenement(*evenement)) continue;
            switch (liste.Traiter(*evenement).activee) {
                case 0:
                    if (auto choix = ChoisirMode(fond, classements, bilans)) {
                        parametres = *choix;
                        return Choix::Jouer;
                    }
                    break;
                case 1: return Choix::Duel;
                case 2: AfficherClassements(fond, classements); break;
                case 3: AfficherBilans(fond, bilans); break;
                case 4: Options(fond); break;
                case 5: Commandes(fond); break;
                case 6: return Choix::Quitter;
                default: break;
            }
        }
        if (!app.Ouverte()) break;

        remplir();

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        decor.DessinerLogo(*app.cible, {CENTRE_X, 96.f}, app.reglages.daltonien);
        liste.Dessiner();
        const Mode dernier = app.reglages.mode;
        DessinerTexte(NomMode(dernier) + Utf8(" · ") + TexteRecord(dernier, classements.Premier(dernier)), 18, 490.f);
        DessinerTexte(TrU("↑↓ choisir · Entrée valider · F11 plein écran", "↑↓ select · Enter confirm · F11 fullscreen"),
                      14, 520.f, GRIS);
        app.Afficher();
    }
    return Choix::Quitter;
}

std::optional<ParametresPartie> Menu::ChoisirMode(const Fond& fond, const Classements& classements, const Bilans& bilans) {
    Liste liste(app, 150.f, 42.f, 20, 640.f, {true});
    liste.Selectionner(static_cast<int>(app.reglages.mode));
    Reglages& r = app.reglages;

    bool aJour = false;
    const auto remplir = [&] {
        liste.Definir({
            Utf8("Marathon · ") + TrU("niveau de départ : ", "start level: ") + Utf8(std::format("< {} >", r.niveauDepart)),
            Utf8(std::format("Sprint · {}", mode::SPRINT_LIGNES)) + TrU(" lignes", " lines"),
            Utf8("Ultra · 2 minutes"),
            Utf8("Zen"),
            Utf8("Ascension"),
            Utf8("Versus · ") + TrU("niveau de l'IA : ", "AI level: ") + Utf8(std::format("< {} >", r.niveauIA)),
            TrU("Retour", "Back"),
        });
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime || liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) return std::nullopt;

            const Liste::Resultat res = liste.Traiter(*evenement);
            // Gauche/droite sur Marathon : niveau de départ
            if (res.delta != 0 && liste.Selection() == 0)
                r.niveauDepart = std::clamp(r.niveauDepart + res.delta, 0, mode::NIVEAU_DEPART_MAX);
            if (res.delta != 0 && liste.Selection() == static_cast<int>(Mode::Versus))
                r.niveauIA = std::clamp(r.niveauIA + res.delta, mode::NIVEAU_IA_MIN, mode::NIVEAU_IA_MAX);
            if (res.activee < 0) continue;
            if (res.activee == NB_MODES) return std::nullopt;

            r.mode = static_cast<Mode>(res.activee);
            app.SauverReglages(); // mémorise le dernier mode choisi
            return ParametresPartie{.mode = r.mode,
                                    .niveauDepart = r.mode == Mode::Marathon ? r.niveauDepart : 0,
                                    .niveauIA = r.niveauIA};
        }
        if (!app.Ouverte()) break;

        remplir();

        static constexpr std::array<std::pair<const char*, const char*>, NB_MODES> descriptions = {{
            {"Un niveau de plus toutes les 10 lignes, jusqu'à la défaite.", "One level up every 10 lines, until you top out."},
            {"Faites 40 lignes le plus vite possible.", "Clear 40 lines as fast as you can."},
            {"Marquez un maximum de points en 2 minutes.", "Score as many points as you can in 2 minutes."},
            {"Sans gravité ni défaite : jouez à votre rythme.", "No gravity, no game over: play at your own pace."},
            {"Franchissez des paliers et choisissez une carte : bonus, ou pacte qui rapporte plus de points.",
             "Clear tiers and pick a card: a bonus, or a pact that scores more points."},
            {"Affrontez une IA : vos lignes lui envoient des déchets, et inversement.",
             "Face an AI: your lines send it garbage, and the other way round."},
        }};

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(TrU("Mode de jeu", "Game mode"), 80.f);
        liste.Dessiner();
        if (liste.Selection() < NB_MODES) {
            const Mode m = static_cast<Mode>(liste.Selection());
            const auto& [fr, en] = descriptions[static_cast<size_t>(m)];
            DessinerTexte(TrU(fr, en), 17, 455.f, GRIS);
            if (m == Mode::Versus) {
                const BilanVersus& v = bilans.Versus(r.niveauIA);
                DessinerTexte(v.victoires + v.defaites == 0
                                  ? TrU("Pas encore de partie contre ce niveau", "No game against this level yet")
                                  : TrU("Victoires : ", "Wins: ") + Utf8(std::format("{} · ", v.victoires)) + TrU("Défaites : ", "Losses: ") +
                                        Utf8(std::format("{} · ", v.defaites)) + TrU("Meilleure série : ", "Best streak: ") +
                                        Utf8(std::to_string(v.meilleureSerie)),
                              19, 490.f, JAUNE);
            } else
                DessinerTexte(TexteRecord(m, classements.Premier(m)), 19, 490.f, JAUNE);
        }
        AfficherImage(aJour);
    }
    return std::nullopt;
}

void Menu::AfficherClassements(const Fond& fond, const Classements& classements) {
    // Versus n'a pas de classement : l'onglet de départ est alors le premier
    int onglet = static_cast<int>(app.reglages.mode) < NB_MODES_CLASSES ? static_cast<int>(app.reglages.mode) : 0;
    constexpr float LARGEUR_ONGLET = 120.f;
    constexpr std::array colonnes = {215.f, 355.f, 490.f, 625.f};

    bool aJour = false;
    while (app.Ouverte()) {
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime)) {
            if (app.GererEvenement(*evenement)) continue;
            if (evenement->is<sf::Event::KeyPressed>()) {
                switch (Appui(*evenement)) {
                    case Touche::Escape:
                    case Touche::Enter:
                    case Touche::Backspace: return;
                    case Touche::Left:  onglet = (onglet + NB_MODES_CLASSES - 1) % NB_MODES_CLASSES; break;
                    case Touche::Right: onglet = (onglet + 1) % NB_MODES_CLASSES; break;
                    default: break;
                }
            } else if (const auto* molette = evenement->getIf<sf::Event::MouseWheelScrolled>()) {
                if (molette->delta != 0.f) onglet = (onglet + (molette->delta > 0.f ? NB_MODES_CLASSES - 1 : 1)) % NB_MODES_CLASSES;
            } else if (const auto* clic = evenement->getIf<sf::Event::MouseButtonPressed>()) {
                // Clic sur un onglet pour le choisir, ailleurs pour revenir
                const sf::Vector2f p = app.fenetre.mapPixelToCoords(clic->position);
                if (std::abs(p.y - 100.f) < 20.f && std::abs(p.x - CENTRE_X) < 300.f)
                    onglet = std::clamp(static_cast<int>((p.x - (CENTRE_X - 300.f)) / LARGEUR_ONGLET), 0, NB_MODES_CLASSES - 1);
                else
                    return;
            }
        }
        if (!app.Ouverte()) break;

        const Mode m = static_cast<Mode>(onglet);
        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();

        // Carte du tableau, onglet choisi en pastille de la couleur du mode, lignes alternées
        const auto& table = classements.Table(m);
        formes.clear();
        AjouterCarte(formes, {{170.f, 126.f}, {560.f, 374.f}});
        formes::AjouterRectangleArrondi(formes, {{CENTRE_X - 295.f + LARGEUR_ONGLET * static_cast<float>(onglet), 85.f}, {LARGEUR_ONGLET - 10.f, 30.f}},
                                        15.f, Attenuer(CouleurMode(m, app.reglages.daltonien), 0.4f));
        for (size_t i = 0; i < table.size(); i += 2)
            formes::AjouterRectangleArrondi(formes, {{182.f, 168.f + 31.f * static_cast<float>(i)}, {536.f, 28.f}}, 8.f,
                                            {255, 255, 255, 8});
        app.cible->draw(formes);
        DessinerTitre(TrU("Classements", "Leaderboards"), 45.f);

        for (int i = 0; i < NB_MODES_CLASSES; i++)
            DessinerTexte(NomMode(static_cast<Mode>(i)), 18, {CENTRE_X - 240.f + LARGEUR_ONGLET * static_cast<float>(i), 100.f},
                          i == onglet ? theme::TEXTE : GRIS, LARGEUR_ONGLET - 14.f);

        const std::array<sf::String, 4> entetes = {Utf8("#"), m == Mode::Sprint ? TrU("TEMPS", "TIME") : Utf8("SCORE"),
                                                   TrU("LIGNES", "LINES"), Utf8("DATE")};
        texte.setLetterSpacing(2.2f);
        for (size_t c = 0; c < entetes.size(); c++)
            DessinerTexte(entetes[c], 12, {colonnes[c], 148.f}, theme::ETIQUETTE, 150.f);
        texte.setLetterSpacing(1.f);

        if (table.empty())
            DessinerTexte(TrU("Aucune partie classée pour l'instant", "No ranked game yet"), 20, 300.f, GRIS);
        // Or, argent et bronze pour les trois premiers
        constexpr std::array<sf::Color, 3> MEDAILLES = {JAUNE, sf::Color(205, 210, 225), sf::Color(215, 145, 80)};
        for (size_t i = 0; i < table.size(); i++) {
            const EntreeClassement& e = table[i];
            const float y = 182.f + 31.f * static_cast<float>(i);
            const sf::Color rang = i < MEDAILLES.size() ? MEDAILLES[i] : GRIS;
            DessinerTexte(Utf8(std::to_string(i + 1)), 18, {colonnes[0], y}, rang, 60.f);
            DessinerTexte(Utf8(ValeurClassee(m, e)), 18, {colonnes[1], y}, i == 0 ? JAUNE : theme::TEXTE, 150.f);
            DessinerTexte(Utf8(FormaterNombre(e.lignes)), 18, {colonnes[2], y}, theme::TEXTE, 120.f);
            DessinerTexte(Utf8(e.date.empty() ? "—" : e.date), 15, {colonnes[3], y}, GRIS, 160.f);
        }

        DessinerTexte(TrU("←→ changer de mode · Échap retour", "←→ switch mode · Esc back"), 15, 520.f, GRIS);
        AfficherImage(aJour);
    }
}

// Durée longue : « 3 h 05 min » ou « 12 min »
std::string DureeLongue(long long ms) {
    const long long minutes = ms / 60000;
    if (minutes >= 60) return std::format("{} h {:02} min", minutes / 60, minutes % 60);
    return std::format("{} min", minutes);
}

void Menu::AfficherBilans(const Fond& fond, const Bilans& bilans, int pageInitiale) {
    constexpr int NB_PAGES = 2;
    int page = pageInitiale;
    constexpr float LARGEUR_ONGLET = 200.f;

    bool aJour = false;
    while (app.Ouverte()) {
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime)) {
            if (app.GererEvenement(*evenement)) continue;
            if (evenement->is<sf::Event::KeyPressed>()) {
                switch (Appui(*evenement)) {
                    case Touche::Escape:
                    case Touche::Enter:
                    case Touche::Backspace: return;
                    case Touche::Left:
                    case Touche::Right: page = (page + 1) % NB_PAGES; break;
                    default: break;
                }
            } else if (evenement->is<sf::Event::MouseWheelScrolled>()) {
                page = (page + 1) % NB_PAGES;
            } else if (const auto* clic = evenement->getIf<sf::Event::MouseButtonPressed>()) {
                // Clic sur un onglet pour le choisir, ailleurs pour revenir
                const sf::Vector2f p = app.fenetre.mapPixelToCoords(clic->position);
                if (std::abs(p.y - 100.f) < 20.f && std::abs(p.x - CENTRE_X) < LARGEUR_ONGLET)
                    page = p.x < CENTRE_X ? 0 : 1;
                else
                    return;
            }
        }
        if (!app.Ouverte()) break;

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        formes.clear();
        AjouterCarte(formes, {{80.f, 126.f}, {740.f, 374.f}});
        formes::AjouterRectangleArrondi(
            formes, {{CENTRE_X - LARGEUR_ONGLET + 5.f + LARGEUR_ONGLET * static_cast<float>(page), 85.f}, {LARGEUR_ONGLET - 10.f, 30.f}},
            15.f, Attenuer(theme::OR, 0.3f));
        app.cible->draw(formes);
        DessinerTitre(TrU("Statistiques", "Statistics"), 45.f);
        DessinerTexte(TrU("Tous les modes", "All modes"), 18, {CENTRE_X - LARGEUR_ONGLET / 2.f, 100.f},
                      page == 0 ? theme::TEXTE : GRIS, LARGEUR_ONGLET - 20.f);
        DessinerTexte(TrU("Versus contre l'IA", "Versus against the AI"), 18, {CENTRE_X + LARGEUR_ONGLET / 2.f, 100.f},
                      page == 1 ? theme::TEXTE : GRIS, LARGEUR_ONGLET - 20.f);

        const auto entete = [&](const sf::String& chaine, float x) {
            texte.setLetterSpacing(2.2f);
            DessinerTexte(chaine, 12, {x, 150.f}, theme::ETIQUETTE, 100.f);
            texte.setLetterSpacing(1.f);
        };

        if (page == 0) {
            constexpr std::array colonnes = {150.f, 270.f, 365.f, 465.f, 580.f, 675.f, 760.f};
            const std::array<sf::String, 7> titres = {Utf8("MODE"),           TrU("PARTIES", "GAMES"), TrU("LIGNES", "LINES"),
                                                      TrU("PIÈCES", "PIECES"), TrU("DURÉE", "TIME"),    Utf8("TETRIS"),
                                                      TrU("COMBO", "COMBO")};
            for (size_t c = 0; c < colonnes.size(); c++) entete(titres[c], colonnes[c]);

            BilanMode total;
            for (int i = 0; i < NB_MODES; i++) {
                const BilanMode& b = bilans.Du(static_cast<Mode>(i));
                total.parties += b.parties;
                total.lignes += b.lignes;
                total.pieces += b.pieces;
                total.tempsMs += b.tempsMs;
                total.tetris += b.tetris;
                total.comboMax = std::max(total.comboMax, b.comboMax);
            }
            const auto ligne = [&](const sf::String& nom, const BilanMode& b, float y, sf::Color couleur) {
                DessinerTexte(nom, 17, {colonnes[0], y}, couleur, 110.f);
                const std::array<std::string, 6> valeurs = {FormaterNombre(b.parties), FormaterNombre(b.lignes),
                                                            FormaterNombre(b.pieces),  DureeLongue(b.tempsMs),
                                                            FormaterNombre(b.tetris),
                                                            b.comboMax > 0 ? "×" + std::to_string(b.comboMax) : "—"};
                for (size_t c = 0; c < valeurs.size(); c++)
                    DessinerTexte(Utf8(valeurs[c]), 17, {colonnes[c + 1], y}, b.parties == 0 ? GRIS : theme::TEXTE, 100.f);
            };
            for (int i = 0; i < NB_MODES; i++)
                ligne(NomMode(static_cast<Mode>(i)), bilans.Du(static_cast<Mode>(i)), 185.f + 36.f * static_cast<float>(i),
                      CouleurMode(static_cast<Mode>(i), app.reglages.daltonien));
            formes.clear();
            formes::AjouterRectangleArrondi(formes, {{100.f, 396.f}, {700.f, 1.f}}, 0.f, theme::BORD);
            app.cible->draw(formes);
            ligne(TrU("Total", "Total"), total, 424.f, JAUNE);
            if (total.parties == 0)
                DessinerTexte(TrU("Aucune partie jouée pour l'instant", "No game played yet"), 15, 470.f, GRIS);
        } else {
            constexpr std::array colonnes = {170.f, 295.f, 410.f, 520.f, 650.f};
            const std::array<sf::String, 5> titres = {TrU("NIVEAU DE L'IA", "AI LEVEL"), TrU("VICTOIRES", "WINS"),
                                                      TrU("DÉFAITES", "LOSSES"), TrU("SÉRIE", "STREAK"),
                                                      TrU("MEILLEURE SÉRIE", "BEST STREAK")};
            for (size_t c = 0; c < colonnes.size(); c++) entete(titres[c], colonnes[c]);
            for (int n = mode::NIVEAU_IA_MIN; n <= mode::NIVEAU_IA_MAX; n++) {
                const BilanVersus& v = bilans.Versus(n);
                const float y = 195.f + 52.f * static_cast<float>(n - 1);
                const bool joue = v.victoires + v.defaites > 0;
                DessinerTexte(Utf8(std::to_string(n)), 20, {colonnes[0], y}, theme::TEXTE, 100.f);
                const std::array<int, 4> valeurs = {v.victoires, v.defaites, v.serie, v.meilleureSerie};
                for (size_t c = 0; c < valeurs.size(); c++)
                    DessinerTexte(Utf8(std::to_string(valeurs[c])), 20, {colonnes[c + 1], y}, joue ? theme::TEXTE : GRIS, 100.f);
            }
        }
        DessinerTexte(TrU("←→ changer de page · Échap retour", "←→ switch page · Esc back"), 15, 520.f, GRIS);
        AfficherImage(aJour);
    }
}

// ---------------------------------------------------------------------------------------------
// Options
// ---------------------------------------------------------------------------------------------

void Menu::EcranReglages(const Fond& fond, const sf::String& titre, std::span<const ElementReglage> elements) {
    Liste liste(app, 145.f, 42.f, 20, 700.f);
    const int retour = static_cast<int>(elements.size());

    bool aJour = false;
    const auto remplir = [&] {
        std::vector<sf::String> lignes;
        for (const ElementReglage& e : elements) lignes.push_back(e.libelle());
        lignes.push_back(TrU("Retour", "Back"));
        liste.Definir(std::move(lignes));
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime || liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) {
                app.SauverReglages();
                return;
            }
            const Liste::Resultat res = liste.Traiter(*evenement);
            const int ligne = res.activee >= 0 ? res.activee : liste.Selection();
            if (res.activee < 0 && res.delta == 0) continue;
            if (ligne == retour) {
                if (res.activee < 0) continue;
                app.SauverReglages();
                return;
            }
            // Valider une valeur l'augmente (et revient au début après la fin) ; ←→ la modifie
            elements[static_cast<size_t>(ligne)].modifier(res.activee >= 0 ? 1 : res.delta, res.activee >= 0);
        }
        if (!app.Ouverte()) break;

        remplir();

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(titre, 70.f);
        liste.Dessiner();
        DessinerTexte(TrU("↑↓ choisir · ←→ ou molette modifier · Échap retour",
                          "↑↓ select · ←→ or wheel change · Esc back"),
                      15, 520.f, GRIS);
        AfficherImage(aJour);
    }
    app.SauverReglages();
}

void Menu::Options(const Fond& fond) {
    Reglages& r = app.reglages;
    auto booleen = [](bool& valeur) { return [&valeur](int, bool) { valeur = !valeur; }; };
    auto nombre = [](int& valeur, Bornes bornes) {
        return [&valeur, bornes](int delta, bool valide) { Ajuster(valeur, bornes, delta, valide); };
    };

    const std::vector<ElementReglage> jeu = {
        {[&] { return TrU("Délai avant répétition : ", "Delayed auto shift: ") + Duree(r.dasMs, "aucun", "none"); },
         nombre(r.dasMs, Reglages::BORNES_DAS)},
        {[&] { return TrU("Vitesse de répétition : ", "Auto repeat rate: ") + Duree(r.arrMs, "instantanée", "instant"); },
         nombre(r.arrMs, Reglages::BORNES_ARR)},
        {[&] { return TrU("Descente rapide : ", "Soft drop speed: ") + Duree(r.descenteDouceMs, "instantanée", "instant"); },
         nombre(r.descenteDouceMs, Reglages::BORNES_DESCENTE)},
        {[&] { return TrU("Délai de verrouillage : ", "Lock delay: ") + Duree(r.verrouillageMs, "aucun", "none"); },
         nombre(r.verrouillageMs, Reglages::BORNES_VERROUILLAGE)},
        {[&] { return TrU("Pièce fantôme : ", "Ghost piece: ") + OuiNon(r.fantome); }, booleen(r.fantome)},
        {[&] { return TrU("Fantôme de course : ", "Race ghost: ") + OuiNon(r.fantomeCourse); },
         booleen(r.fantomeCourse)},
        {[&] { return TrU("Rotation et garde anticipées (IRS/IHS) : ", "Initial rotation/hold (IRS/IHS): ") +
                      OuiNon(r.rotationAnticipee); },
         booleen(r.rotationAnticipee)},
    };

    const std::vector<ElementReglage> affichage = {
        {[&] { return TrU("Mouvements fluides : ", "Smooth movement: ") + OuiNon(r.mouvementsFluides); },
         booleen(r.mouvementsFluides)},
        {[&] { return TrU("Effets visuels : ", "Visual effects: ") + OuiNon(r.effets); }, booleen(r.effets)},
        {[&] { return TrU("Secousses du plateau : ", "Board shake: ") + OuiNon(r.secousses); }, booleen(r.secousses)},
        {[&] { return TrU("Synchro verticale : ", "V-sync: ") + OuiNon(r.synchroVerticale); },
         [&](int, bool) {
             r.synchroVerticale = !r.synchroVerticale;
             app.AppliquerSynchroVerticale();
         }},
        {[&] {
             return TrU("Images par seconde max : ", "Max frame rate: ") +
                    (r.limiteImages == 0 ? Utf8("auto") : Utf8(std::to_string(r.limiteImages)));
         },
         [&](int delta, bool valide) { r.limiteImages = LimiteVoisine(r.limiteImages, delta, valide); }},
        {[&] { return TrU("Plein écran : ", "Fullscreen: ") + OuiNon(r.pleinEcran); },
         [&](int, bool) {
             r.pleinEcran = !r.pleinEcran;
             app.AppliquerPleinEcran();
         }},
    };

    const std::vector<ElementReglage> accessibilite = {
        {[&] { return TrU("Palette pour daltoniens : ", "Colorblind palette: ") + OuiNon(r.daltonien); }, booleen(r.daltonien)},
        {[&] { return TrU("Motifs sur les pièces : ", "Piece patterns: ") + OuiNon(r.motifs); }, booleen(r.motifs)},
        {[&] { return TrU("Taille du texte des menus : ", "Menu text size: ") + Utf8(std::format("{} %", r.tailleTexte)); },
         nombre(r.tailleTexte, Reglages::BORNES_TAILLE_TEXTE)},
    };

    Liste liste(app, 175.f, 48.f, 22, 460.f, {true});
    bool aJour = false;
    const auto remplir = [&] {
        liste.Definir({TrU("Jeu", "Gameplay"), TrU("Affichage", "Display"), TrU("Accessibilité", "Accessibility"),
                       TrU("Langue : Français", "Language: English"), TrU("Valeurs par défaut", "Reset to defaults"),
                       TrU("Retour", "Back")});
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime || liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) {
                app.SauverReglages();
                return;
            }
            const Liste::Resultat res = liste.Traiter(*evenement);
            const bool langueModifiee = res.delta != 0 && liste.Selection() == 3;
            switch (langueModifiee ? 3 : res.activee) {
                case 0: EcranReglages(fond, TrU("Jeu", "Gameplay"), jeu); break;
                case 1: EcranReglages(fond, TrU("Affichage", "Display"), affichage); break;
                case 2: EcranReglages(fond, TrU("Accessibilité", "Accessibility"), accessibilite); break;
                case 3:
                    r.langue = r.langue == Langue::Francais ? Langue::Anglais : Langue::Francais;
                    DefinirLangue(r.langue);
                    app.SauverReglages();
                    break;
                case 4: {
                    const bool pleinEcranAvant = r.pleinEcran;
                    r.ReinitialiserOptions();
                    if (r.pleinEcran != pleinEcranAvant) app.AppliquerPleinEcran();
                    else app.AppliquerSynchroVerticale();
                    app.SauverReglages();
                    break;
                }
                case 5:
                    app.SauverReglages();
                    return;
                default: break;
            }
        }
        if (!app.Ouverte()) break;

        remplir();

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(TrU("Options", "Options"), 80.f);
        liste.Dessiner();
        DessinerTexte(TrU("↑↓ choisir · Entrée valider · Échap retour", "↑↓ select · Enter confirm · Esc back"), 15, 520.f, GRIS);
        AfficherImage(aJour);
    }
    app.SauverReglages();
}

void Menu::Commandes(const Fond& fond) {
    Liste liste(app, 128.f, 33.f, 17, 820.f);
    Reglages& r = app.reglages;
    const int LIGNE_DEFAUT = NB_ACTIONS;
    const int LIGNE_RETOUR = NB_ACTIONS + 1;
    std::optional<Action> enAttente; // action qui attend une nouvelle touche ou un bouton

    auto terminerSaisie = [&] {
        enAttente.reset();
        traduireManette = true;
    };

    bool aJour = false;
    const auto remplir = [&] {
        auto liste2 = [](const std::array<int, TOUCHES_PAR_ACTION>& codes) {
            sf::String resultat = touches::Nom(codes[0]);
            if (codes[1] != AUCUNE_TOUCHE) resultat += " / " + touches::Nom(codes[1]);
            return resultat;
        };
        std::vector<sf::String> lignes;
        for (int a = 0; a < NB_ACTIONS; a++) {
            const Action action = static_cast<Action>(a);
            sf::String ligne = touches::NomAction(action) + TrU(" : ", ": ");
            if (enAttente == action)
                ligne += TrU("appuyez sur une touche ou un bouton…", "press a key or a button…");
            else
                ligne += liste2(r.Touches(action)) + TrU("    ·    manette : ", "    ·    gamepad: ") + liste2(r.Boutons(action));
            lignes.push_back(ligne);
        }
        lignes.push_back(TrU("Touches par défaut", "Reset to defaults"));
        lignes.push_back(TrU("Retour", "Back"));
        liste.Definir(std::move(lignes));
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime || liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;

            if (enAttente) {
                if (const auto* touche = evenement->getIf<sf::Event::KeyPressed>()) {
                    const bool attribuable = touches::Attribuable(touche->code);
                    if (touche->code != Touche::Escape && attribuable)
                        r.AssignerTouche(*enAttente, touches::CodeTouche(touche->code));
                    if (touche->code == Touche::Escape || attribuable) terminerSaisie();
                } else if (evenement->is<sf::Event::MouseButtonPressed>()) {
                    terminerSaisie();
                } else {
                    // Manette : premier bouton ou direction franche
                    for (const manette::Entree& entree : app.traducteur.Traduire(*evenement)) {
                        if (!entree.appui) continue;
                        r.AssignerBouton(*enAttente, entree.code);
                        terminerSaisie();
                        break;
                    }
                }
                continue;
            }

            if (Echap(*evenement)) {
                app.SauverReglages();
                return;
            }
            if (liste.Selection() < NB_ACTIONS) {
                const Action action = static_cast<Action>(liste.Selection());
                if (Appui(*evenement) == Touche::Backspace) {
                    r.EffacerTouches(action);
                    continue;
                }
                if (Appui(*evenement) == Touche::Delete) {
                    r.EffacerBoutons(action);
                    continue;
                }
            }

            const int activee = liste.Traiter(*evenement).activee;
            if (activee >= 0 && activee < NB_ACTIONS) {
                enAttente = static_cast<Action>(activee);
                traduireManette = false; // les boutons doivent arriver bruts pour être attribués
            } else if (activee == LIGNE_DEFAUT) {
                const Reglages defaut = touches::ParDefaut();
                r.touches = defaut.touches;
                r.manette = defaut.manette;
            } else if (activee == LIGNE_RETOUR) {
                app.SauverReglages();
                return;
            }
        }
        if (!app.Ouverte()) break;

        remplir();

        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(TrU("Commandes", "Controls"), 36.f);
        DessinerTexte(enAttente ? TrU("Échap ou clic : annuler", "Esc or click: cancel")
                                : TrU("Entrée : changer · Retour arrière : effacer le clavier · Suppr : effacer la manette · Échap : retour",
                                      "Enter: change · Backspace: clear keyboard · Delete: clear gamepad · Esc: back"),
                      14, 84.f, GRIS);
        liste.Dessiner();
        AfficherImage(aJour);
    }
    traduireManette = true;
    app.SauverReglages();
}

// ---------------------------------------------------------------------------------------------
// En partie
// ---------------------------------------------------------------------------------------------

bool Menu::ConfirmerSurFond(const Fond& fond, const std::string& question) {
    Liste liste(app, 290.f, 52.f, 24, 320.f, {true});

    bool aJour = false;
    const auto remplir = [&] {
        liste.Definir({TrU("Non", "No"), TrU("Oui", "Yes")});
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, fond.anime || liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) return false;
            const int activee = liste.Traiter(*evenement).activee;
            if (activee >= 0) return activee == 1;
        }
        if (!app.Ouverte()) break;

        remplir();
        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTexte(Utf8(question), 34, 200.f);
        liste.Dessiner();
        AfficherImage(aJour);
    }
    return false;
}

bool Menu::Confirmer(const sf::Texture& scene, const std::string& question) {
    PreparerFlou(scene);
    return ConfirmerSurFond({[&] { DessinerFondFlou(); }, false}, question);
}

bool Menu::Pause(const sf::Texture& scene) {
    PreparerFlou(scene);
    const Fond fond{[&] { DessinerFondFlou(); }, false};

    Liste liste(app, 250.f, 52.f, 24, 380.f, {true});

    bool aJour = false;
    const auto remplir = [&] {
        liste.Definir({TrU("Reprendre", "Resume"), TrU("Options", "Options"), TrU("Commandes", "Controls"),
                       TrU("Abandonner", "Quit game")});
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            const Touche touche = Appui(*evenement);
            if (touche == Touche::Escape ||
                (touche != Touche::Unknown && app.reglages.ActionDe(touches::CodeTouche(touche)) == Action::Pause))
                return false;

            switch (liste.Traiter(*evenement).activee) {
                case 0: return false;
                case 1: Options(fond); break;
                case 2: Commandes(fond); break;
                case 3:
                    if (ConfirmerSurFond(fond, Tr("Abandonner la partie ?", "Quit this game?"))) return true;
                    break;
                default: break;
            }
        }
        if (!app.Ouverte()) break;

        remplir();
        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(Utf8("Pause"), 160.f);
        liste.Dessiner();
        AfficherImage(aJour);
    }
    return false;
}

int Menu::ChoisirCarte(const sf::Texture& scene, const EtatAscension& etat) {
    PreparerFlou(scene);
    const Fond fond{[&] { DessinerFondFlou(); }, false};

    Liste liste(app, 190.f, 56.f, 22, 560.f);
    bool aJour = false;
    const auto remplir = [&] {
        std::vector<sf::String> lignes;
        for (const Carte c : etat.proposees) {
            sf::String ligne = NomCarte(c);
            if (carte::EstPacte(c))
                ligne += TrU(" · PACTE +", " · PACT +") + Utf8(std::format("{} %", carte::BonusScore(c)));
            else if (etat.A(c)) ligne += Utf8(std::format(" ×{}", etat.Exemplaires(c) + 1));
            lignes.push_back(ligne);
        }
        liste.Definir(std::move(lignes));
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            // Pas d'Échap : la partie attend un choix
            const Liste::Resultat res = liste.Traiter(*evenement);
            if (res.activee >= 0) return res.activee;
        }
        if (!app.Ouverte()) break;

        remplir();
        app.cible->clear(theme::FOND_BAS);
        fond.dessiner();
        DessinerTitre(TrU("Palier ", "Tier ") + Utf8(std::to_string(etat.palier)) + TrU(" franchi", " cleared"), 80.f);
        DessinerTexte(TrU("Choisissez une carte pour la suite de la partie", "Pick a card for the rest of the game"), 17, 135.f,
                      GRIS);
        liste.Dessiner();
        const Carte choisie = etat.proposees[static_cast<size_t>(liste.Selection())];
        DessinerTexte(DescriptionCarte(choisie), 17, 410.f, theme::TEXTE);
        if (carte::EstPacte(choisie))
            DessinerTexte(TrU("Un pacte durcit la partie mais multiplie le score.", "A pact makes the game harder but multiplies your score."),
                          15, 440.f, JAUNE);
        AfficherImage(aJour);
    }
    return 0;
}

void Menu::CompteARebours(const sf::Texture& scene) {
    const float duree = 3.f * cst::COMPTE_A_REBOURS_S;
    sf::Clock horloge;

    while (app.Ouverte()) {
        const float t = horloge.getElapsedTime().asSeconds();
        if (t >= duree) return;

        while (const std::optional evenement = Lire()) app.GererEvenement(*evenement);
        if (!app.Ouverte()) return;

        const int chiffre = 3 - static_cast<int>(t / cst::COMPTE_A_REBOURS_S);
        const float progression = std::fmod(t, cst::COMPTE_A_REBOURS_S) / cst::COMPTE_A_REBOURS_S;

        const sf::FloatRect zone = app.ZoneVisible();
        sf::RectangleShape voile(zone.size);
        voile.setPosition(zone.position);
        voile.setFillColor(sf::Color(0, 0, 0, 110));

        app.cible->clear(theme::FOND_BAS);
        DessinerDansZone(scene);
        app.cible->draw(voile);

        // Chaque chiffre apparaît en grand puis rétrécit en s'effaçant
        texte.setString(std::to_string(chiffre));
        texte.setFillColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * (1.f - std::pow(progression, 3.f)))));
        const float zoom = 1.f + 0.6f * std::pow(1.f - progression, 3.f);
        PlacerTexte(texte, 90, {CENTRE_X, CENTRE_Y}, app.Echelle(), zoom);
        app.cible->draw(texte);
        app.Afficher();
    }
}

Menu::Choix Menu::FinDuel(const sf::Texture& scene, int gagnant) {
    PreparerFlou(scene);
    Liste liste(app, 250.f, 52.f, 24, 380.f, {true});

    bool aJour = false;
    const auto remplir = [&] {
        liste.Definir({TrU("Revanche", "Rematch"), TrU("Menu principal", "Main menu"), TrU("Quitter", "Quit")});
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) return Choix::MenuPrincipal;
            switch (liste.Traiter(*evenement).activee) {
                case 0: return Choix::Duel;
                case 1: return Choix::MenuPrincipal;
                case 2: return Choix::Quitter;
                default: break;
            }
        }
        if (!app.Ouverte()) break;

        remplir();
        app.cible->clear(theme::FOND_BAS);
        DessinerFondFlou();
        DessinerTitre(gagnant == 0 ? TrU("Égalité", "Draw")
                                   : TrU("Joueur ", "Player ") + Utf8(std::to_string(gagnant)) + TrU(" gagne !", " wins!"),
                      120.f);
        liste.Dessiner();
        AfficherImage(aJour);
    }
    return Choix::Quitter;
}

Menu::Choix Menu::FinDePartie(const sf::Texture& scene, const ResumePartie& resume,
                              const std::function<void()>& revoir) {
    PreparerFlou(scene);
    const Mode m = resume.parametres.mode;

    // Entrées du menu : « Revoir la partie » seulement si le journal est disponible
    enum class Entree { Recommencer, Revoir, MenuPrincipal, Quitter };
    std::vector<Entree> entrees = {Entree::Recommencer};
    if (revoir) entrees.push_back(Entree::Revoir);
    entrees.insert(entrees.end(), {Entree::MenuPrincipal, Entree::Quitter});
    Liste liste(app, 366.f, 40.f, 20, 380.f, {true});

    bool aJour = false;
    const auto remplir = [&] {
        std::vector<sf::String> libelles;
        for (Entree e : entrees) {
            switch (e) {
                case Entree::Recommencer:   libelles.push_back(TrU("Recommencer", "Play again")); break;
                case Entree::Revoir:        libelles.push_back(TrU("Revoir la partie", "Watch replay")); break;
                case Entree::MenuPrincipal: libelles.push_back(TrU("Menu principal", "Main menu")); break;
                case Entree::Quitter:       libelles.push_back(TrU("Quitter", "Quit")); break;
            }
        }
        liste.Definir(std::move(libelles));
    };
    while (app.Ouverte()) {
        remplir();
        while (const std::optional evenement = ProchainEvenement(aJour, liste.EnAnimation())) {
            if (app.GererEvenement(*evenement)) continue;
            if (Echap(*evenement)) return Choix::MenuPrincipal;
            const int activee = liste.Traiter(*evenement).activee;
            if (activee < 0) continue;
            switch (entrees[static_cast<size_t>(activee)]) {
                case Entree::Recommencer: return Choix::Jouer;
                case Entree::Revoir:
                    revoir();
                    aJour = false;
                    break;
                case Entree::MenuPrincipal: return Choix::MenuPrincipal;
                case Entree::Quitter: return Choix::Quitter;
            }
        }
        if (!app.Ouverte()) break;

        remplir();

        sf::String titre = TrU("Partie terminée", "Game over");
        if (m == Mode::Sprint && resume.objectifAtteint) titre = TrU("Sprint terminé !", "Sprint complete!");
        if (m == Mode::Ultra && resume.objectifAtteint) titre = TrU("Temps écoulé !", "Time's up!");
        if (m == Mode::Zen) titre = TrU("Session zen terminée", "Zen session over");
        if (m == Mode::Ascension) titre = TrU("Ascension terminée", "Ascension over");
        if (m == Mode::Versus) titre = resume.objectifAtteint ? TrU("Victoire !", "Victory!") : TrU("Défaite", "Defeat");

        // Résultat principal : temps en Sprint réussi, score sinon
        sf::String principal;
        if (m == Mode::Sprint)
            principal = resume.objectifAtteint ? Utf8(FormaterTemps(resume.temps))
                                               : TrU("Objectif non atteint", "Not finished");
        else
            principal = Utf8(FormaterNombre(resume.score)) + Utf8(" pts");

        sf::String classement;
        sf::Color couleurClassement = sf::Color::White;
        if (m == Mode::Versus) {
            classement = TrU("IA niveau ", "AI level ") + Utf8(std::to_string(resume.parametres.niveauIA)) + Utf8(" · ") +
                         TrU("série de victoires : ", "win streak: ") + Utf8(std::to_string(resume.versus.serie)) +
                         Utf8(std::format(" ({} {})", Tr("meilleure", "best"), resume.versus.meilleureSerie));
            couleurClassement = GRIS;
        } else if (resume.rang == 0) {
            classement = TrU("Nouveau record !", "New record!");
            couleurClassement = JAUNE;
        } else if (resume.rang > 0) {
            classement = Utf8(LangueActuelle() == Langue::Anglais ? std::format("Ranked #{}", resume.rang + 1)
                                                                   : std::format("Classé {}e", resume.rang + 1));
        } else {
            classement = TexteRecord(m, resume.premier ? &*resume.premier : nullptr);
            couleurClassement = GRIS;
        }

        // Statistiques en tuiles : petit titre en capitales, valeur en dessous
        const Statistiques& s = resume.stats;
        const float pps = resume.temps > 0.f ? static_cast<float>(s.pieces) / resume.temps : 0.f;
        const std::array<std::pair<sf::String, sf::String>, 8> statistiques = {{
            {TrU("LIGNES", "LINES"), Utf8(FormaterNombre(resume.lignes))},
            m == Mode::Marathon  ? std::pair{TrU("NIVEAU", "LEVEL"), Utf8(std::to_string(resume.niveau))}
            : m == Mode::Ascension ? std::pair{TrU("PALIER", "TIER"), Utf8(std::to_string(resume.niveau))}
            : m == Mode::Versus    ? std::pair{TrU("ENVOYÉES", "SENT"), Utf8(FormaterNombre(s.lignesEnvoyees))}
                                   : std::pair{Utf8("MODE"), NomMode(m)},
            {TrU("DURÉE", "TIME"), Utf8(FormaterTemps(resume.temps))},
            {TrU("PIÈCES", "PIECES"), Utf8(FormaterNombre(s.pieces))},
            {TrU("PIÈCES / S", "PIECES / S"), Utf8(Decimal(pps))},
            {TrU("SIMPLES · DOUBLES", "SINGLES · DOUBLES"),
             Utf8(std::format("{} · {}", s.lignesParType[0], s.lignesParType[1]))},
            {TrU("TRIPLES · TETRIS", "TRIPLES · TETRIS"), Utf8(std::format("{} · {}", s.lignesParType[2], s.lignesParType[3]))},
            {TrU("MEILLEUR COMBO", "BEST COMBO"), Utf8(std::format("×{}", s.comboMax))},
        }};

        app.cible->clear(theme::FOND_BAS);
        DessinerFondFlou();
        const sf::FloatRect carte({150.f, 172.f}, {600.f, 148.f});
        formes.clear();
        AjouterCarte(formes, carte);
        for (int i = 1; i < 4; i++) // séparations entre les colonnes
            formes::AjouterRectangleArrondi(formes, {{carte.position.x + 150.f * static_cast<float>(i), 188.f}, {1.f, 116.f}}, 0.f,
                                            theme::BORD);
        app.cible->draw(formes);

        DessinerTitre(titre, 44.f);
        DessinerTexte(principal, 34, 108.f, resume.rang == 0 ? JAUNE : sf::Color::White);
        DessinerTexte(classement, 20, 146.f, couleurClassement);
        for (size_t i = 0; i < statistiques.size(); i++) {
            const float x = carte.position.x + 75.f + 150.f * static_cast<float>(i % 4);
            const float y = carte.position.y + 26.f + 74.f * static_cast<float>(i / 4);
            texte.setLetterSpacing(1.8f);
            DessinerTexte(statistiques[i].first, 11, {x, y}, theme::ETIQUETTE, 136.f);
            texte.setLetterSpacing(1.f);
            DessinerTexte(statistiques[i].second, 21, {x, y + 26.f}, theme::TEXTE, 136.f);
        }
        liste.Dessiner();
        AfficherImage(aJour);
    }
    return Choix::Quitter;
}
