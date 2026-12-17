// The deck web_export.mjs exports. Points and vectors have no deck item for data made in C++.
#include "slope.h"

using namespace slope;

DeckLoader deck;

int main(int argc, char** argv)
{
    deck.init("web_deck", "deck.yaml", argc, argv);

    vecs X, V;
    for (int i = 0; i < 60; i++) {
        const double a = 2.4 * i, r = 0.15 * std::sqrt(double(i));
        X.push_back(vec(r * std::cos(a), 0.3 * std::sin(3 * a), r * std::sin(a)));
        V.push_back(vec(-std::sin(a), 0.4, std::cos(a)));
    }
    deck.registerObject("cloud", PointCloud::Add(X, 0.04));
    deck.registerObject("vectors", VectorField::Add(X, V, 0.3));

    deck.run();
    return 0;
}
