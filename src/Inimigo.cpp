#include "Inimigo.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <random>
#include <stdexcept>
#include <vector>

#include "Jogador.hpp"
#include "Mapa.hpp"

namespace bomberman {

namespace {

// --- Ajustes da IA (mexa aqui para deixar os inimigos mais ou menos agressivos) ---
// Distancia maxima, em passos de CAMINHO LIVRE (paredes e blocos contam), em que o
// inimigo "percebe" o heroi. Se o heroi esta logo ali, mas atras de um bloco, ele nao sente.
constexpr int RAIO_FARO = 6;
// Probabilidade de, a cada passo, andar em direcao ao heroi quando ele foi percebido.
// Nos outros passos o inimigo vaga ao acaso, entao a perseguicao nunca e implacavel.
// 0 = so vaga (comportamento antigo); 1 = sempre persegue quando percebe.
constexpr double CHANCE_PERSEGUIR = 0.5;

std::mt19937& gerador() {
    static std::mt19937 rng{std::random_device{}()};
    return rng;
}

std::array<Posicao, 4> direcoesEmbaralhadas() {
    std::array<Posicao, 4> direcoes{
        Posicao{1, 0},
        Posicao{-1, 0},
        Posicao{0, 1},
        Posicao{0, -1}
    };
    std::shuffle(direcoes.begin(), direcoes.end(), gerador());
    return direcoes;
}

// Busca em largura a partir de "origem", com no maximo RAIO_FARO passos. Devolve a
// celula vizinha por onde comeca um caminho mais curto ate "alvo", ou nullopt se o alvo
// estiver longe demais ou isolado por paredes, blocos e bombas. A ordem das direcoes e
// embaralhada para que empates entre caminhos equivalentes nao favoreçam sempre o mesmo lado.
std::optional<Posicao> primeiroPassoAte(const ::Mapa& mapa, Posicao origem, Posicao alvo) {
    const int distanciaReta = std::abs(alvo.linha - origem.linha) + std::abs(alvo.coluna - origem.coluna);
    if (distanciaReta == 0 || distanciaReta > RAIO_FARO) {
        return std::nullopt; // um caminho nunca e menor que a distancia em linha reta
    }

    // Janela (2*RAIO_FARO+1)^2 centrada na origem: guarda quais celulas ja foram visitadas
    // sem alocar nada proporcional ao tamanho do mapa.
    constexpr int LADO = 2 * RAIO_FARO + 1;
    std::array<bool, LADO * LADO> visitada{};
    const auto indice = [&](Posicao p) {
        return (p.linha - origem.linha + RAIO_FARO) * LADO + (p.coluna - origem.coluna + RAIO_FARO);
    };

    struct No {
        Posicao posicao;
        int passos;
        Posicao primeiro; // primeira celula do caminho, vizinha da origem
    };
    std::vector<No> fila;
    fila.push_back({origem, 0, origem});
    visitada[indice(origem)] = true;

    for (std::size_t i = 0; i < fila.size(); ++i) {
        const No atual = fila[i];
        if (atual.passos >= RAIO_FARO) {
            continue;
        }
        for (const auto& direcao : direcoesEmbaralhadas()) {
            const Posicao vizinha{atual.posicao.linha + direcao.linha,
                                  atual.posicao.coluna + direcao.coluna};
            if (!mapa.dentroDosLimites(vizinha) || visitada[indice(vizinha)]) {
                continue;
            }
            const bool ehAlvo = vizinha.linha == alvo.linha && vizinha.coluna == alvo.coluna;
            // A celula do heroi conta como alcancada mesmo que ele esteja sobre uma bomba;
            // quem decide se o passo final e possivel e o chamador (podeEntrar).
            if (!ehAlvo && !mapa.podeEntrar(vizinha)) {
                continue;
            }
            visitada[indice(vizinha)] = true;
            const Posicao primeiro = atual.passos == 0 ? vizinha : atual.primeiro;
            if (ehAlvo) {
                return primeiro;
            }
            fila.push_back({vizinha, atual.passos + 1, primeiro});
        }
    }
    return std::nullopt;
}

} // namespace

Inimigo::Inimigo(Posicao posicao)
    : posicao_(posicao)
    , ativo_(true)
{
    if (posicao_.linha < 0 || posicao_.coluna < 0) {
        throw std::invalid_argument("A posicao do inimigo nao pode ser negativa.");
    }
}

Posicao Inimigo::obterPosicao() const {
    return posicao_;
}

bool Inimigo::ativo() const {
    return ativo_;
}

void Inimigo::atualizar(sf::Time deltaTempo, ::Mapa& mapa) {
    // Sem alvo: so vaga ao acaso (comportamento original).
    atualizar(deltaTempo, mapa, std::nullopt);
}

void Inimigo::atualizar(sf::Time deltaTempo, ::Mapa& mapa, std::optional<Posicao> alvo) {
    if (!ativo_ || deltaTempo <= sf::Time::Zero) {
        return;
    }
    if (!mapa.dentroDosLimites(posicao_)) {
        throw std::invalid_argument("O inimigo esta fora dos limites do mapa.");
    }
    if (deltaTempo > sf::seconds(5)) {
        throw std::invalid_argument("A atualizacao do inimigo nao pode superar 5 segundos.");
    }

    const sf::Time intervalo = sf::milliseconds(500);
    tempoAcumulado_ += deltaTempo;
    while (tempoAcumulado_ >= intervalo) {
        tempoAcumulado_ -= intervalo;

        // Aproximacao: se percebe o heroi, anda um passo na direcao dele com certa chance.
        // Se o passo estiver bloqueado (ex.: bomba no caminho), cai no movimento ao acaso.
        if (alvo && std::bernoulli_distribution(CHANCE_PERSEGUIR)(gerador())) {
            const auto proximo = primeiroPassoAte(mapa, posicao_, *alvo);
            if (proximo && mapa.podeEntrar(*proximo)) {
                posicao_ = *proximo;
                continue;
            }
        }

        // Vagar: tenta as quatro direcoes em ordem aleatoria e anda para a primeira livre.
        for (const auto& direcao : direcoesEmbaralhadas()) {
            Posicao destino{
                posicao_.linha + direcao.linha,
                posicao_.coluna + direcao.coluna
            };

            if (mapa.dentroDosLimites(destino) && mapa.podeEntrar(destino)) {
                posicao_ = destino;
                break;
            }
        }
    }
}

void Inimigo::receberExplosao() {
    ativo_ = false;
}

void Inimigo::verificarContato(Jogador& jogador) {
    if (!ativo_) {
        return;
    }

    const Posicao posicaoJogador = jogador.obterPosicao();
    if (posicaoJogador.linha == posicao_.linha && posicaoJogador.coluna == posicao_.coluna) {
        jogador.receberContatoInimigo();
    }
}

} // namespace bomberman