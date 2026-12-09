#include <SFML/Graphics.hpp>
#include "AudioJogo.hpp"
#include "Bomba.hpp"
#include "Explosao.hpp"
#include "Jogador.hpp"
#include "Mapa.hpp"
#include "Menu.hpp"
#include "Partida.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef BOMBERMAN_ASSETS_DIR
#define BOMBERMAN_ASSETS_DIR "assets"
#endif

namespace {
using bomberman::EstadoPartida;
using bomberman::Partida;
using Tecla = sf::Keyboard::Key;
enum class Tela { Menu, Instrucoes, Jogo };
const sf::Color FUNDO{20, 20, 40};
const sf::Color DOURADO{255, 200, 80};
const sf::Color VERDE{100, 235, 155};
const sf::Color SUAVE{180, 190, 210};

struct ErroEntrada : std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};

void texto(sf::RenderWindow& janela, const sf::Font& fonte, const std::string& conteudo,
           unsigned tamanho, sf::Vector2f posicao, sf::Color cor = sf::Color::White) {
    sf::Text desenho(fonte, conteudo, tamanho);
    desenho.setPosition(posicao);
    desenho.setFillColor(cor);
    janela.draw(desenho);
}

void retangulo(sf::RenderWindow& janela, sf::Vector2f posicao, sf::Vector2f tamanho, sf::Color cor) {
    sf::RectangleShape desenho(tamanho);
    desenho.setPosition(posicao);
    desenho.setFillColor(cor);
    janela.draw(desenho);
}

void circulo(sf::RenderWindow& janela, sf::Vector2f centro, float raio, sf::Color cor) {
    sf::CircleShape desenho(raio);
    desenho.setPosition(centro - sf::Vector2f{raio, raio});
    desenho.setFillColor(cor);
    janela.draw(desenho);
}

// Para onde um personagem esta olhando. A ordem casa com NOMES_ORIENTACAO.
enum class Orientacao : std::size_t { Baixo, Esquerda, Direita, Cima };

// Estado puramente visual do jogador (a Partida nao sabe para onde ele olha).
struct AnimacaoJogador {
    Orientacao orientacao = Orientacao::Baixo;
    // Alterna a cada passo. Comeca em true para o primeiro passo mostrar o quadro "-l".
    bool passoDireito = true;
    // Instante (no relogio de animacao) do ultimo passo dado; antigo = personagem parado.
    sf::Time ultimoPasso = sf::seconds(-10.f);
};

// Nomes usados nos arquivos de sprite, na mesma ordem de Orientacao e dos quadros.
constexpr std::array<const char*, 4> NOMES_ORIENTACAO{"down", "left", "right", "up"};
constexpr std::array<const char*, 3> NOMES_QUADRO{"0", "l", "r"};

// Os sprites trazem o fundo verde (#107830) gravado na imagem; pixels a ate esta
// distancia (por canal) dessa cor tambem viram transparentes, porque o sprite de
// morte do inimigo tem pixels quase-verdes na borda.
constexpr int TOLERANCIA_FUNDO = 30;

// Todos os inimigos usam o mesmo desenho; cada variante gira o matiz (em graus) para
// diferencia-los. O inimigo de indice i usa a variante i % VARIANTES_INIMIGO.
constexpr std::size_t VARIANTES_INIMIGO = 3;
constexpr std::array<float, VARIANTES_INIMIGO> MATIZ_INIMIGO{0.f, 120.f, 240.f};

// Tempo que o sprite de morte do inimigo permanece na tela.
const sf::Time DURACAO_CORPO_INIMIGO = sf::seconds(1.f);

// Estado puramente visual de um inimigo. A orientacao e os passos sao deduzidos
// comparando a posicao do quadro atual com a anterior (Inimigo nao expoe a direcao).
struct AnimacaoInimigo {
    Orientacao orientacao = Orientacao::Baixo;
    Posicao ultimaPosicao{0, 0};
    bool vivo = true;
    sf::Time ultimoPasso = sf::seconds(-10.f); // antigo = parado
    sf::Time instanteMorte = sf::seconds(-10.f);
};

// Texturas dos sprites (pixel art 24x24, ampliadas para o tamanho da celula).
// Se algum arquivo faltar, o elemento correspondente volta ao desenho com formas.
struct Sprites {
    sf::Texture chao;
    sf::Texture chaoSombra;
    sf::Texture blocoIndestrutivel; // grey-tile.png
    sf::Texture blocoDestrutivel;   // wall-tile.png
    std::array<sf::Texture, 3> bomba;
    // Melhorias.
    sf::Texture itemFogo;   // AumentoAlcance
    sf::Texture itemBomba;  // BombaExtra
    sf::Texture itemEscudo; // Escudo
    // Partes da explosao: cada sprite ocupa uma posicao especifica no "+" do fogo.
    sf::Texture explosaoCentro;
    sf::Texture explosaoHorizontal;
    sf::Texture explosaoEsquerda; // ponta esquerda do braco horizontal
    sf::Texture explosaoDireita;  // ponta direita do braco horizontal
    sf::Texture explosaoVertical;
    sf::Texture explosaoCima;     // ponta de cima do braco vertical
    sf::Texture explosaoBaixo;    // ponta de baixo do braco vertical
    bool temChao = false;
    bool temChaoSombra = false;
    bool temBlocoIndestrutivel = false;
    bool temBlocoDestrutivel = false;
    bool temBomba = false;
    bool temItemFogo = false;
    bool temItemBomba = false;
    bool temItemEscudo = false;
    // Jogador: [orientacao][quadro], com quadro 0 = parado (-0), 1 = "-l", 2 = "-r".
    std::array<std::array<sf::Texture, 3>, 4> jogador;
    sf::Texture jogadorMorto; // white-dead-0.png
    // Inimigos: [variante de cor][orientacao][quadro], quadros como no jogador.
    std::array<std::array<std::array<sf::Texture, 3>, 4>, VARIANTES_INIMIGO> inimigo;
    sf::Texture inimigoMorto; // ennemy-dead.png (igual para todas as variantes)
    bool temExplosao = false; // so vale se as 7 partes foram carregadas
    bool temJogador = false;  // so vale se os 12 quadros de movimento foram carregados
    bool temJogadorMorto = false;
    bool temInimigo = false;  // so vale se os 12 quadros (e as variantes) foram criados
    bool temInimigoMorto = false;
};

bool carregarTextura(sf::Texture& textura, const std::string& caminho) {
    if (!textura.loadFromFile(caminho)) {
        std::cerr << "Aviso: sprite nao encontrado em: " << caminho << std::endl;
        return false;
    }
    textura.setSmooth(false); // pixel art: sem suavizacao ao ampliar
    return true;
}

// Torna transparentes os pixels cuja cor esta a ate "tolerancia" (por canal) de "fundo".
void removerFundo(sf::Image& imagem, sf::Color fundo, int tolerancia) {
    const sf::Vector2u tamanho = imagem.getSize();
    for (unsigned y = 0; y < tamanho.y; ++y) {
        for (unsigned x = 0; x < tamanho.x; ++x) {
            const sf::Color cor = imagem.getPixel({x, y});
            if (std::abs(cor.r - fundo.r) <= tolerancia && std::abs(cor.g - fundo.g) <= tolerancia
                && std::abs(cor.b - fundo.b) <= tolerancia) {
                imagem.setPixel({x, y}, sf::Color(cor.r, cor.g, cor.b, 0));
            }
        }
    }
}

// Le a imagem do disco ja sem o fundo verde, para o chao aparecer atras do personagem.
bool carregarImagemSemFundo(sf::Image& imagem, const std::string& caminho, sf::Color fundo) {
    if (!imagem.loadFromFile(caminho)) {
        std::cerr << "Aviso: sprite nao encontrado em: " << caminho << std::endl;
        return false;
    }
    removerFundo(imagem, fundo, TOLERANCIA_FUNDO);
    return true;
}

bool criarTextura(sf::Texture& textura, const sf::Image& imagem, const std::string& origem) {
    if (!textura.loadFromImage(imagem)) {
        std::cerr << "Aviso: nao foi possivel criar a textura de: " << origem << std::endl;
        return false;
    }
    textura.setSmooth(false);
    return true;
}

bool carregarTexturaSemFundo(sf::Texture& textura, const std::string& caminho, sf::Color fundo) {
    sf::Image imagem;
    return carregarImagemSemFundo(imagem, caminho, fundo) && criarTextura(textura, imagem, caminho);
}

// Gira o matiz (HSV) dos pixels visiveis em "graus" (0 a 360). Branco, cinza e preto
// nao tem matiz e continuam iguais; so as cores mudam.
void girarMatiz(sf::Image& imagem, float graus) {
    if (graus == 0.f) return;
    const sf::Vector2u tamanho = imagem.getSize();
    for (unsigned y = 0; y < tamanho.y; ++y) {
        for (unsigned x = 0; x < tamanho.x; ++x) {
            const sf::Color cor = imagem.getPixel({x, y});
            if (cor.a == 0) continue;
            const float r = cor.r / 255.f;
            const float g = cor.g / 255.f;
            const float b = cor.b / 255.f;
            const float maximo = std::max({r, g, b});
            const float croma = maximo - std::min({r, g, b});
            if (croma <= 0.f) continue; // tons de cinza

            // RGB -> matiz em [0, 6) (cada unidade vale 60 graus), ja somando a rotacao.
            float matiz;
            if (maximo == r) matiz = std::fmod((g - b) / croma, 6.f);
            else if (maximo == g) matiz = (b - r) / croma + 2.f;
            else matiz = (r - g) / croma + 4.f;
            matiz = std::fmod(matiz * 60.f + graus + 360.f, 360.f) / 60.f;

            // Matiz -> RGB, mantendo a saturacao e o brilho originais.
            const float meio = croma * (1.f - std::fabs(std::fmod(matiz, 2.f) - 1.f));
            float r1 = 0.f, g1 = 0.f, b1 = 0.f;
            switch (static_cast<int>(matiz)) {
            case 0: r1 = croma; g1 = meio; break;
            case 1: r1 = meio; g1 = croma; break;
            case 2: g1 = croma; b1 = meio; break;
            case 3: g1 = meio; b1 = croma; break;
            case 4: r1 = meio; b1 = croma; break;
            default: r1 = croma; b1 = meio; break;
            }
            const float base = maximo - croma;
            const auto canal = [base](float v) {
                return static_cast<std::uint8_t>(std::lround((v + base) * 255.f));
            };
            imagem.setPixel({x, y}, sf::Color(canal(r1), canal(g1), canal(b1), cor.a));
        }
    }
}

// Inimigos: ennemy-<down|left|right|up>-<0|l|r>.png e ennemy-dead.png. Cada arquivo e
// lido uma vez e as variantes de cor sao geradas na memoria a partir da mesma imagem.
void carregarSpritesInimigo(Sprites& s, const std::string& pasta, sf::Color fundo) {
    std::array<std::array<sf::Image, 3>, 4> imagens;
    bool completo = true;
    for (std::size_t o = 0; o < NOMES_ORIENTACAO.size(); ++o) {
        for (std::size_t q = 0; q < NOMES_QUADRO.size(); ++q) {
            const std::string arquivo = pasta + "/ennemy-" + NOMES_ORIENTACAO[o] + "-" + NOMES_QUADRO[q] + ".png";
            if (!carregarImagemSemFundo(imagens[o][q], arquivo, fundo)) completo = false;
        }
    }
    if (completo) {
        s.temInimigo = true;
        for (std::size_t v = 0; v < VARIANTES_INIMIGO; ++v) {
            for (std::size_t o = 0; o < NOMES_ORIENTACAO.size(); ++o) {
                for (std::size_t q = 0; q < NOMES_QUADRO.size(); ++q) {
                    sf::Image variante = imagens[o][q];
                    girarMatiz(variante, MATIZ_INIMIGO[v]);
                    if (!criarTextura(s.inimigo[v][o][q], variante, "variante de cor do inimigo")) {
                        s.temInimigo = false;
                    }
                }
            }
        }
    }
    // O sprite de morte tem paleta propria; fica sem rotacao de matiz.
    s.temInimigoMorto = carregarTexturaSemFundo(s.inimigoMorto, pasta + "/ennemy-dead.png", fundo);
}

Sprites carregarSprites(const std::string& pasta) {
    Sprites s;
    s.temChao = carregarTextura(s.chao, pasta + "/green-sheet.png");
    s.temChaoSombra = carregarTextura(s.chaoSombra, pasta + "/green-tile-with-shadow.png");
    s.temBlocoIndestrutivel = carregarTextura(s.blocoIndestrutivel, pasta + "/grey-tile.png");
    s.temBlocoDestrutivel = carregarTextura(s.blocoDestrutivel, pasta + "/wall-tile.png");
    s.temBomba = true;
    for (std::size_t i = 0; i < s.bomba.size(); ++i) {
        if (!carregarTextura(s.bomba[i], pasta + "/set-bomb-" + std::to_string(i) + ".png")) {
            s.temBomba = false;
        }
    }

    s.temItemFogo = carregarTextura(s.itemFogo, pasta + "/item-fire.png");
    // O arquivo pode se chamar item-bomb.png ou item-bomba.png; aceita os dois.
    s.temItemBomba = carregarTextura(s.itemBomba, pasta + "/item-bomb.png")
        || carregarTextura(s.itemBomba, pasta + "/item-bomba.png");
    s.temItemEscudo = carregarTextura(s.itemEscudo, pasta + "/item-shield.png");

    // Carrega todas as partes (sem curto-circuito) para avisar de cada arquivo faltando.
    const bool partes[] = {
        carregarTextura(s.explosaoCentro, pasta + "/bomb-explode-ctr.png"),
        carregarTextura(s.explosaoHorizontal, pasta + "/bomb-explode-hrz.png"),
        carregarTextura(s.explosaoEsquerda, pasta + "/bomb-explode-hrz-l.png"),
        carregarTextura(s.explosaoDireita, pasta + "/bomb-explode-hrz-r.png"),
        carregarTextura(s.explosaoVertical, pasta + "/bomb-explode-vrt.png"),
        carregarTextura(s.explosaoCima, pasta + "/bomb-explode-vrt-u.png"),
        carregarTextura(s.explosaoBaixo, pasta + "/bomb-explode-vrt-d.png"),
    };
    s.temExplosao = std::all_of(std::begin(partes), std::end(partes), [](bool ok) { return ok; });

    // Jogador: white-<down|left|right|up>-<0|l|r>.png e white-dead-0.png.
    const sf::Color fundoSprites{0x10, 0x78, 0x30};
    s.temJogador = true;
    for (std::size_t o = 0; o < NOMES_ORIENTACAO.size(); ++o) {
        for (std::size_t q = 0; q < NOMES_QUADRO.size(); ++q) {
            const std::string arquivo = pasta + "/white-" + NOMES_ORIENTACAO[o] + "-" + NOMES_QUADRO[q] + ".png";
            if (!carregarTexturaSemFundo(s.jogador[o][q], arquivo, fundoSprites)) {
                s.temJogador = false;
            }
        }
    }
    s.temJogadorMorto = carregarTexturaSemFundo(s.jogadorMorto, pasta + "/white-dead-0.png", fundoSprites);

    carregarSpritesInimigo(s, pasta, fundoSprites);
    return s;
}

// Desenha a textura inteira ocupando uma celula quadrada de tamanho "lado".
void sprite(sf::RenderWindow& janela, const sf::Texture& textura, sf::Vector2f posicao, float lado) {
    sf::Sprite desenho(textura);
    const auto tamanho = sf::Vector2f{textura.getSize()};
    desenho.setPosition(posicao);
    desenho.setScale({lado / tamanho.x, lado / tamanho.y});
    janela.draw(desenho);
}

Orientacao orientacaoDoDeslocamento(Posicao deslocamento) {
    if (deslocamento.linha < 0) return Orientacao::Cima;
    if (deslocamento.linha > 0) return Orientacao::Baixo;
    return deslocamento.coluna < 0 ? Orientacao::Esquerda : Orientacao::Direita;
}

// Escolhe o quadro do jogador: logo apos um passo alterna entre "-l" e "-r"
// (pernas esquerda/direita); sem passos recentes, mostra o quadro parado "-0".
// A janela de 200 ms e maior que o intervalo de 140 ms entre passos com a tecla
// segurada, entao a caminhada fica continua e o personagem so "para" ao soltar.
const sf::Texture& spriteJogador(const Sprites& sprites, const AnimacaoJogador& animacao, sf::Time agora) {
    const sf::Time duracaoPasso = sf::milliseconds(200);
    const bool andando = agora - animacao.ultimoPasso < duracaoPasso;
    const std::size_t quadro = !andando ? 0 : (animacao.passoDireito ? 2 : 1);
    return sprites.jogador[static_cast<std::size_t>(animacao.orientacao)][quadro];
}

// Quadro do inimigo: enquanto anda, alterna as pernas "-l"/"-r"; parado, mostra "-0".
// Ele da um passo a cada 500 ms, entao 600 ms sem passo significa que parou de verdade
// (cercado). A troca de pernas e por tempo (a cada 200 ms) para a caminhada nao ficar
// congelada num quadro entre dois passos; "indice" desencontra o ritmo dos inimigos.
const sf::Texture& spriteInimigo(const Sprites& sprites, const AnimacaoInimigo& animacao,
                                 std::size_t indice, sf::Time agora) {
    const bool andando = agora - animacao.ultimoPasso < sf::milliseconds(600);
    std::size_t quadro = 0;
    if (andando) {
        const auto tempo = static_cast<std::size_t>(agora.asMilliseconds() / 200);
        quadro = 1 + (tempo + indice) % 2;
    }
    return sprites.inimigo[indice % VARIANTES_INIMIGO][static_cast<std::size_t>(animacao.orientacao)][quadro];
}

// Compara cada inimigo com o quadro anterior: se mudou de celula, deduz a orientacao
// do deslocamento e registra o passo; se deixou de estar ativo, registra o instante da
// morte. Deve rodar uma vez por quadro, depois de atualizar a partida.
void atualizarAnimacaoInimigos(std::vector<AnimacaoInimigo>& animacoes, const Partida& partida, sf::Time agora) {
    const auto& inimigos = partida.obterInimigos();
    if (animacoes.size() != inimigos.size()) {
        // Fase nova (ou primeiro quadro): parte do estado atual, sem inventar passos.
        animacoes.assign(inimigos.size(), AnimacaoInimigo{});
        for (std::size_t i = 0; i < inimigos.size(); ++i) {
            animacoes[i].ultimaPosicao = inimigos[i].obterPosicao();
            animacoes[i].vivo = inimigos[i].ativo();
        }
        return;
    }
    for (std::size_t i = 0; i < inimigos.size(); ++i) {
        auto& animacao = animacoes[i];
        if (animacao.vivo && !inimigos[i].ativo()) {
            animacao.vivo = false;
            animacao.instanteMorte = agora;
        }
        const Posicao posicao = inimigos[i].obterPosicao();
        const int dLinha = posicao.linha - animacao.ultimaPosicao.linha;
        const int dColuna = posicao.coluna - animacao.ultimaPosicao.coluna;
        if (dLinha != 0 || dColuna != 0) {
            // Se um quadro longo juntou varios passos, vale o eixo de maior deslocamento.
            animacao.orientacao = orientacaoDoDeslocamento(
                std::abs(dLinha) >= std::abs(dColuna) ? Posicao{dLinha, 0} : Posicao{0, dColuna});
            animacao.ultimoPasso = agora;
            animacao.ultimaPosicao = posicao;
        }
    }
}

std::optional<Posicao> direcao(Tecla tecla) {
    switch (tecla) {
    case Tecla::W: case Tecla::Up: return Posicao{-1, 0};
    case Tecla::S: case Tecla::Down: return Posicao{1, 0};
    case Tecla::A: case Tecla::Left: return Posicao{0, -1};
    case Tecla::D: case Tecla::Right: return Posicao{0, 1};
    default: return std::nullopt;
    }
}

void desenharMenu(sf::RenderWindow& janela, const sf::Font& fonte, const bomberman::Menu& menu, const sf::Sprite& fundo) {
    janela.draw(fundo);
    const auto& opcoes = menu.getOpcoes();
    for (std::size_t i = 0; i < opcoes.size(); ++i) {
        const bool selecionado = static_cast<int>(i) == menu.getIndiceSelecionado();
        texto(janela, fonte, (selecionado ? "> " : "  ") + opcoes[i], 30,
              {285.f, 250.f + static_cast<float>(i) * 60.f}, selecionado ? VERDE : sf::Color::White);
    }
}

void desenharInstrucoes(sf::RenderWindow& janela, const sf::Font& fonte) {
    texto(janela, fonte, "INSTRUCOES", 34, {270.f, 16.f}, DOURADO);
    float y = 70.f;
    for (const auto& secao : bomberman::Menu::getInstrucoes()) {
        texto(janela, fonte, secao.titulo, 18, {55.f, y}, DOURADO);
        y += 23.f;
        for (const auto& linha : secao.linhas) {
            texto(janela, fonte, linha, 16, {70.f, y});
            y += 19.f;
        }
        y += 7.f;
    }
    texto(janela, fonte, "Esc: voltar ao menu", 17, {320.f, 568.f}, SUAVE);
}

void desenharPartida(sf::RenderWindow& janela, const sf::Font& fonte, const Partida& partida,
                     const Sprites& sprites, sf::Time tempoAnimacao,
                     const AnimacaoJogador& animacaoJogador,
                     const std::vector<AnimacaoInimigo>& animacoesInimigos) {
    const auto& mapa = partida.obterMapa();
    const auto& jogador = partida.obterJogador();
    const auto inimigosVivos = std::count_if(partida.obterInimigos().begin(), partida.obterInimigos().end(),
                                            [](const auto& inimigo) { return inimigo.ativo(); });
    texto(janela, fonte, "BOMBERMAN", 26, {30.f, 12.f}, DOURADO);
    texto(janela, fonte, "Fase: " + std::to_string(partida.obterNumeroFase()) + "/"
          + std::to_string(partida.obterQuantidadeFases()), 19, {350.f, 18.f}, DOURADO);
    texto(janela, fonte, "Inimigos: " + std::to_string(inimigosVivos), 19, {625.f, 18.f});
    texto(janela, fonte, "Bombas: " + std::to_string(jogador.obterBombasAtivas()) + "/"
          + std::to_string(jogador.obterLimiteBombas()) + "     Alcance: "
          + std::to_string(jogador.obterAlcance()) + "     Escudo: " + (jogador.temEscudo() ? "sim" : "nao"),
          18, {160.f, 52.f});
    texto(janela, fonte, inimigosVivos == 0 ? "Saida liberada! Entre para concluir a fase."
          : "Elimine os inimigos para liberar a saida.", 16, {245.f, 79.f}, inimigosVivos == 0 ? VERDE : SUAVE);

    const float lado = std::min({48.f, 704.f / mapa.obterColunas(), 432.f / mapa.obterLinhas()});
    const sf::Vector2f origem{(800.f - lado * mapa.obterColunas()) / 2.f, 108.f};
    const auto canto = [&](Posicao p) {
        return origem + sf::Vector2f{p.coluna * lado, p.linha * lado};
    };
    const auto centro = [&](Posicao p) { return canto(p) + sf::Vector2f{lado / 2.f, lado / 2.f}; };
    for (int linha = 0; linha < mapa.obterLinhas(); ++linha) {
        for (int coluna = 0; coluna < mapa.obterColunas(); ++coluna) {
            const Posicao p{linha, coluna};
            const auto pos = canto(p);
            // Chao: a variante sombreada fica logo abaixo de um bloco (a sombra
            // do sprite esta no topo da celula).
            const bool sombra = mapa.obterBloco(Posicao{linha - 1, coluna}) != nullptr;
            if (sombra && sprites.temChaoSombra) {
                sprite(janela, sprites.chaoSombra, pos, lado);
            } else if (sprites.temChao) {
                sprite(janela, sprites.chao, pos, lado);
            } else {
                retangulo(janela, pos, {lado - 1.f, lado - 1.f},
                          (linha + coluna) % 2 == 0 ? sf::Color(35, 46, 54) : sf::Color(40, 52, 59));
            }
            if (const auto* bloco = mapa.obterBloco(p)) {
                const bool parede = bloco->obterTipo() == TipoBloco::Indestrutivel;
                if (parede && sprites.temBlocoIndestrutivel) {
                    sprite(janela, sprites.blocoIndestrutivel, pos, lado);
                } else if (!parede && sprites.temBlocoDestrutivel) {
                    sprite(janela, sprites.blocoDestrutivel, pos, lado);
                } else {
                    retangulo(janela, pos + sf::Vector2f{2.f, 2.f}, {lado - 5.f, lado - 5.f},
                              parede ? sf::Color(93, 111, 132) : sf::Color(167, 108, 63));
                    retangulo(janela, pos + sf::Vector2f{5.f, 5.f}, {lado - 11.f, 3.f},
                              parede ? sf::Color(132, 152, 173) : sf::Color(220, 158, 99));
                    if (!parede) {
                        retangulo(janela, pos + sf::Vector2f{3.f, lado / 2.f}, {lado - 7.f, 2.f}, FUNDO);
                        retangulo(janela, pos + sf::Vector2f{lado / 2.f, 3.f}, {2.f, lado / 2.f - 3.f}, FUNDO);
                    }
                }
            }
            if (const auto* melhoria = mapa.obterMelhoria(p)) {
                const auto tipoMelhoria = melhoria->getTipo();
                if (tipoMelhoria == bomberman::TipoMelhoria::AumentoAlcance && sprites.temItemFogo) {
                    sprite(janela, sprites.itemFogo, pos, lado);
                } else if (tipoMelhoria == bomberman::TipoMelhoria::BombaExtra && sprites.temItemBomba) {
                    sprite(janela, sprites.itemBomba, pos, lado);
                } else if (tipoMelhoria == bomberman::TipoMelhoria::Escudo && sprites.temItemEscudo) {
                    sprite(janela, sprites.itemEscudo, pos, lado);
                } else {
                    // Sprite do item ausente: desenho antigo (quadrado colorido com a letra).
                    std::string letra = "E";
                    sf::Color cor{80, 195, 255};
                    if (tipoMelhoria == bomberman::TipoMelhoria::AumentoAlcance) {
                        letra = "A"; cor = DOURADO;
                    } else if (tipoMelhoria == bomberman::TipoMelhoria::BombaExtra) {
                        letra = "B"; cor = VERDE;
                    }
                    retangulo(janela, pos + sf::Vector2f{10.f, 10.f}, {lado - 20.f, lado - 20.f}, cor);
                    texto(janela, fonte, letra, 21, pos + sf::Vector2f{17.f, 9.f}, FUNDO);
                }
            }
        }
    }
    const auto saida = canto(mapa.obterSaida());
    retangulo(janela, saida + sf::Vector2f{9.f, 6.f}, {lado - 18.f, lado - 12.f},
              inimigosVivos == 0 ? VERDE : sf::Color(110, 115, 128));
    retangulo(janela, saida + sf::Vector2f{14.f, 11.f}, {lado - 28.f, lado - 17.f}, FUNDO);
    circulo(janela, saida + sf::Vector2f{lado - 18.f, lado / 2.f}, 2.f, DOURADO);

    for (std::size_t i = 0; i < partida.obterQuantidadeBombas(); ++i) {
        const auto p = partida.obterBomba(i).getPosicao();
        if (sprites.temBomba) {
            // Pulsa em ciclo 0 -> 1 -> 2 -> 1, trocando de estagio a cada 150 ms.
            static constexpr std::array<std::size_t, 4> CICLO{0, 1, 2, 1};
            const auto passo = static_cast<std::size_t>(tempoAnimacao.asMilliseconds() / 150);
            sprite(janela, sprites.bomba[CICLO[passo % CICLO.size()]], canto({p.y, p.x}), lado);
            continue;
        }
        const auto c = centro({p.y, p.x});
        circulo(janela, c, lado * 0.32f, sf::Color(185, 190, 200));
        circulo(janela, c, lado * 0.27f, sf::Color(15, 16, 24));
        retangulo(janela, c + sf::Vector2f{1.f, -lado * 0.35f}, {4.f, 9.f}, DOURADO);
    }
    for (std::size_t i = 0; i < partida.obterQuantidadeExplosoes(); ++i) {
        const auto& celulas = partida.obterExplosao(i).getCelulasAtingidas();
        if (celulas.empty()) continue;

        // A primeira celula e sempre a origem (centro). As demais ficam na mesma
        // linha ou na mesma coluna dela, entao o deslocamento (dx, dy) em relacao
        // a origem diz de que braco a celula faz parte.
        const sf::Vector2i origem = celulas.front();

        // Tamanho real de cada braco: pode ser menor que o alcance da bomba se um
        // bloco interrompeu o fogo. A ultima celula do braco e a ponta.
        int esquerda = 0, direita = 0, cima = 0, baixo = 0;
        for (const auto& c : celulas) {
            const int dx = c.x - origem.x;
            const int dy = c.y - origem.y;
            if (dy == 0 && dx < 0) esquerda = std::max(esquerda, -dx);
            else if (dy == 0 && dx > 0) direita = std::max(direita, dx);
            else if (dx == 0 && dy < 0) cima = std::max(cima, -dy);
            else if (dx == 0 && dy > 0) baixo = std::max(baixo, dy);
        }

        for (const auto& c : celulas) {
            const auto pos = canto({c.y, c.x});
            if (!sprites.temExplosao) {
                // Sem os sprites: desenho antigo.
                retangulo(janela, pos + sf::Vector2f{3.f, 3.f}, {lado - 6.f, lado - 6.f}, sf::Color(255, 120, 45, 220));
                retangulo(janela, pos + sf::Vector2f{12.f, 12.f}, {lado - 24.f, lado - 24.f}, DOURADO);
                continue;
            }
            const int dx = c.x - origem.x;
            const int dy = c.y - origem.y;
            const sf::Texture* textura = &sprites.explosaoCentro;
            if (dy == 0 && dx < 0) {
                textura = (-dx == esquerda) ? &sprites.explosaoEsquerda : &sprites.explosaoHorizontal;
            } else if (dy == 0 && dx > 0) {
                textura = (dx == direita) ? &sprites.explosaoDireita : &sprites.explosaoHorizontal;
            } else if (dx == 0 && dy < 0) {
                textura = (-dy == cima) ? &sprites.explosaoCima : &sprites.explosaoVertical;
            } else if (dx == 0 && dy > 0) {
                textura = (dy == baixo) ? &sprites.explosaoBaixo : &sprites.explosaoVertical;
            }
            sprite(janela, *textura, pos, lado);
        }
    }
    const auto personagem = [&](Posicao p, sf::Color cor, bool escudo) {
        const auto c = centro(p);
        if (escudo) circulo(janela, c, lado * 0.43f, sf::Color(80, 195, 255));
        circulo(janela, c, lado * 0.32f, cor);
        circulo(janela, c + sf::Vector2f{-6.f, -3.f}, 3.f, FUNDO);
        circulo(janela, c + sf::Vector2f{6.f, -3.f}, 3.f, FUNDO);
    };
    const auto& inimigos = partida.obterInimigos();
    for (std::size_t i = 0; i < inimigos.size(); ++i) {
        const auto& inimigo = inimigos[i];
        const AnimacaoInimigo* animacao = i < animacoesInimigos.size() ? &animacoesInimigos[i] : nullptr;
        if (inimigo.ativo()) {
            if (sprites.temInimigo && animacao) {
                sprite(janela, spriteInimigo(sprites, *animacao, i, tempoAnimacao),
                       canto(inimigo.obterPosicao()), lado);
            } else {
                personagem(inimigo.obterPosicao(), sf::Color(240, 95, 110), false);
            }
        } else if (sprites.temInimigoMorto && animacao
                   && tempoAnimacao - animacao->instanteMorte < DURACAO_CORPO_INIMIGO) {
            // Inimigo atingido: o sprite de morte fica um instante e depois some.
            sprite(janela, sprites.inimigoMorto, canto(inimigo.obterPosicao()), lado);
        }
    }
    if (jogador.ativo()) {
        if (sprites.temJogador) {
            // Escudo: bolha translucida atras do sprite.
            if (jogador.temEscudo()) {
                circulo(janela, centro(jogador.obterPosicao()), lado * 0.43f, sf::Color(80, 195, 255, 170));
            }
            sprite(janela, spriteJogador(sprites, animacaoJogador, tempoAnimacao),
                   canto(jogador.obterPosicao()), lado);
        } else {
            personagem(jogador.obterPosicao(), VERDE, jogador.temEscudo());
        }
    } else if (sprites.temJogadorMorto) {
        // Jogador atingido: o sprite de morte fica na celula onde ele caiu.
        sprite(janela, sprites.jogadorMorto, canto(jogador.obterPosicao()), lado);
    }
    texto(janela, fonte, "WASD / setas: mover    Espaco: bomba    R: reiniciar    Esc: menu", 16, {145.f, 548.f});
    texto(janela, fonte, "Itens: A = alcance   B = bomba extra   E = escudo", 15, {230.f, 574.f}, SUAVE);
}

void desenharAviso(sf::RenderWindow& janela, const sf::Font& fonte,
                   const std::string& titulo, const std::string& detalhe, sf::Color cor) {
    retangulo(janela, {0.f, 0.f}, {800.f, 600.f}, sf::Color(10, 12, 22, 195));
    retangulo(janela, {145.f, 205.f}, {510.f, 190.f}, FUNDO);
    texto(janela, fonte, titulo, 38, {270.f, 225.f}, cor);
    texto(janela, fonte, detalhe, 19, {185.f, 292.f});
    texto(janela, fonte, "Esc: voltar ao menu", 17, {315.f, 345.f}, SUAVE);
}

int executar(int argc, char* argv[]) {
    if (argc > 2) throw ErroEntrada("Numero de argumentos invalido. Use --ajuda.");
    if (argc == 2) {
        const std::string argumento = argv[1];
        if (argumento != "--ajuda" && argumento != "--help") {
            throw ErroEntrada("Opcao desconhecida. Use --ajuda.");
        }
        std::cout << "Uso: Bomberman [--ajuda|--help]\n"
                  << "Sem argumentos: abre o menu principal do jogo.\n"
                  << "Menu: Setas/W/S e Enter. Jogo: WASD/setas, Espaco para bomba.\n"
                  << "Sao 4 mapas fixos. A porta liberada leva ao proximo.\n"
                  << "Conclua o quarto mapa para vencer o jogo.\n"
                  << "R repete a fase; Enter reinicia apos derrota; Esc volta ao menu.\n"
                  << "Apos vencer, Enter ou R inicia um novo jogo.\n"
                  << "A partida pausa quando a janela perde o foco.\n";
        return 0;
    }

    sf::Font fonte;
    const std::string caminhoFonte = std::string(BOMBERMAN_ASSETS_DIR) + "/fonts/tuffy.ttf";
    if (!fonte.openFromFile(caminhoFonte)) {
        throw std::runtime_error("Nao foi possivel carregar a fonte: " + caminhoFonte);
    }

    // Carregamento da imagem de fundo
    sf::Texture texturaFundo;
    std::string caminhoImagem = std::string(BOMBERMAN_ASSETS_DIR) + "/img/fundo.png";
    if (!texturaFundo.loadFromFile(caminhoImagem)) {
        std::cerr << "Aviso: Imagem de fundo nao encontrada em: " << caminhoImagem << std::endl;
    }
    sf::Sprite fundo(texturaFundo);

    // Sprites do jogo (chao, blocos e bombas)
    const Sprites sprites = carregarSprites(std::string(BOMBERMAN_ASSETS_DIR) + "/img");
    const sf::Clock relogioAnimacao;

    sf::RenderWindow janela(sf::VideoMode({800, 600}), "Bomberman", sf::Style::Titlebar | sf::Style::Close);
    janela.setFramerateLimit(60);
    janela.setKeyRepeatEnabled(false);
    bomberman::AudioJogo audio(std::string(BOMBERMAN_ASSETS_DIR) + "/sounds");
    bomberman::Menu menu;
    Partida partida;
    Tela tela = Tela::Menu;
    sf::Clock relogio;
    sf::Time esperaMovimento = sf::Time::Zero;
    std::vector<Tecla> teclasMovimento;
    std::vector<Tecla> comandos;
    AnimacaoJogador animacao;
    std::vector<AnimacaoInimigo> animacoesInimigos; // um por inimigo da fase; vazio = reiniciar
    const auto limparEntrada = [&] {
        teclasMovimento.clear();
        comandos.clear();
        esperaMovimento = sf::Time::Zero;
    };
    const auto iniciar = [&](bool novoJogo) {
        if (novoJogo) partida.iniciarFase();
        else partida.reiniciarFase();
        audio.parar();
        audio.iniciarMusica();
        tela = Tela::Jogo;
        limparEntrada();
        animacao = AnimacaoJogador{}; // volta a olhar para baixo, parado
        animacoesInimigos.clear();    // recriadas a partir da fase recem-carregada
    };
    // Move o jogador e atualiza a animacao: a orientacao muda mesmo se o passo for
    // bloqueado; a perna so alterna quando ele realmente anda.
    const auto mover = [&](Posicao deslocamento) {
        animacao.orientacao = orientacaoDoDeslocamento(deslocamento);
        if (partida.moverJogador(deslocamento)) {
            animacao.passoDireito = !animacao.passoDireito;
            animacao.ultimoPasso = relogioAnimacao.getElapsedTime();
        }
    };

    while (janela.isOpen()) {
        sf::Time dt = relogio.restart();
        comandos.clear();
        bool mudouContexto = false;
        bool moveuPorEvento = false;
        while (const auto evento = janela.pollEvent()) {
            if (evento->is<sf::Event::Closed>()) {
                janela.close();
                break;
            }
            if (evento->is<sf::Event::FocusLost>() || evento->is<sf::Event::FocusGained>()) {
                limparEntrada();
                mudouContexto = true;
                if (evento->is<sf::Event::FocusLost>() && tela == Tela::Jogo) {
                    audio.pausar();
                } else if (evento->is<sf::Event::FocusGained>()) {
                    audio.retomar();
                }
            }
            if (const auto* solta = evento->getIf<sf::Event::KeyReleased>()) {
                teclasMovimento.erase(std::remove(teclasMovimento.begin(), teclasMovimento.end(), solta->code),
                                      teclasMovimento.end());
            }
            const auto* tecla = evento->getIf<sf::Event::KeyPressed>();
            if (!tecla || !janela.hasFocus()) continue;
            const auto codigo = tecla->code;
            if (tela == Tela::Menu) {
                if (codigo == Tecla::Up || codigo == Tecla::W) menu.navegarAnterior();
                else if (codigo == Tecla::Down || codigo == Tecla::S) menu.navegarProxima();
                else if (codigo == Tecla::Enter) {
                    switch (menu.confirmarSelecao()) {
                    case bomberman::OpcaoMenu::NovoJogo: iniciar(true); break;
                    case bomberman::OpcaoMenu::Instrucoes: tela = Tela::Instrucoes; break;
                    case bomberman::OpcaoMenu::Sair: janela.close(); break;
                    default: break;
                    }
                    mudouContexto = true;
                }
            } else if (codigo == Tecla::Escape) {
                partida.encerrarFase();
                audio.parar();
                audio.pararMusica();
                tela = Tela::Menu;
                limparEntrada();
                mudouContexto = true;
            } else if (tela == Tela::Jogo) {
                const bool acabou = partida.obterEstado() != EstadoPartida::EmAndamento;
                if (codigo == Tecla::R || (acabou && codigo == Tecla::Enter)) {
                    iniciar(partida.obterEstado() == EstadoPartida::Vitoria);
                    mudouContexto = true;
                } else if (!acabou && codigo == Tecla::Space) {
                    comandos.push_back(codigo);
                } else if (!acabou && direcao(codigo)) {
                    if (std::find(teclasMovimento.begin(), teclasMovimento.end(), codigo) == teclasMovimento.end()) {
                        teclasMovimento.push_back(codigo);
                        comandos.push_back(codigo);
                    }
                }
            }
        }
        if (!janela.isOpen()) break;
        // Nao aplicar o tempo anterior ao inicio/reinicio ou ao retorno de uma pausa.
        if (mudouContexto) dt = sf::Time::Zero;
        if (tela == Tela::Jogo && janela.hasFocus()) {
            // O tempo decorrido pertence ao estado anterior aos novos comandos.
            // Uma bomba criada agora nao pode receber o tempo do quadro passado.
            partida.atualizar(dt);
            for (auto comando : comandos) {
                if (partida.obterEstado() != EstadoPartida::EmAndamento) break;
                if (comando == Tecla::Space) {
                    partida.colocarBomba();
                } else if (auto passo = direcao(comando)) {
                    mover(*passo);
                    esperaMovimento = sf::milliseconds(140);
                    moveuPorEvento = true;
                }
            }
            if (partida.obterEstado() == EstadoPartida::EmAndamento) {
                if (!moveuPorEvento) esperaMovimento -= dt;
                if (!teclasMovimento.empty() && esperaMovimento <= sf::Time::Zero) {
                    mover(*direcao(teclasMovimento.back()));
                    // No maximo um passo por quadro; atrasos nao provocam saltos.
                    esperaMovimento = sf::milliseconds(140);
                }
            } else {
                limparEntrada();
            }
            if (partida.obterEstado() == EstadoPartida::Vitoria && partida.avancarFase()) {
                audio.parar();
                limparEntrada();
                animacao = AnimacaoJogador{}; // novo mapa: recomeca olhando para baixo
                animacoesInimigos.clear();
                relogio.restart();
            }
            // Eventos registram cada ocorrencia, inclusive explosoes que nasceram
            // e expiraram durante um quadro longo. Consumir evita repetir sons.
            for (auto evento : partida.consumirEventos()) audio.tocar(evento);
        }

        if (tela == Tela::Jogo) {
            atualizarAnimacaoInimigos(animacoesInimigos, partida, relogioAnimacao.getElapsedTime());
        }

        janela.clear(FUNDO);
        if (tela == Tela::Menu) desenharMenu(janela, fonte, menu, fundo);
        else if (tela == Tela::Instrucoes) desenharInstrucoes(janela, fonte);
        else {
            desenharPartida(janela, fonte, partida, sprites, relogioAnimacao.getElapsedTime(), animacao,
                           animacoesInimigos);
            if (partida.obterEstado() == EstadoPartida::Vitoria) {
                desenharAviso(janela, fonte, "VOCE VENCEU!",
                              "4 fases concluidas! Enter ou R para novo jogo.", VERDE);
            } else if (partida.obterEstado() == EstadoPartida::Derrota) {
                desenharAviso(janela, fonte, "FIM DE JOGO", "Tente outra vez! Enter ou R reinicia a fase.", DOURADO);
            } else if (!janela.hasFocus()) {
                desenharAviso(janela, fonte, "PAUSADO", "Volte para esta janela para continuar.", SUAVE);
            }
        }
        janela.display();
    }
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    try { return executar(argc, argv); }
    catch (const ErroEntrada& e) {
        std::cerr << "Erro de entrada: " << e.what() << '\n';
        return 2;
    }
    catch (const std::exception& e) {
        std::cerr << "Erro: " << e.what() << '\n';
        return 1;
    }
    catch (...) {
        std::cerr << "Erro: excecao desconhecida.\n";
        return 1;
    }
}