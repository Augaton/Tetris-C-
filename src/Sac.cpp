#include "Sac.h"

#include <algorithm>

Sac::Sac(unsigned graine) : rng(graine), rngRegles(graine ^ 0x5bd1e995u) {
    pieces.reserve(NB_TYPES + 16);
}

unsigned Sac::Hasard(unsigned borne) {
    return borne == 0 ? 0 : static_cast<unsigned>(rngRegles() % borne);
}

TypePiece Sac::Tirer() {
    if (pieces.empty()) {
        for (int i = 0; i < NB_TYPES; i++) pieces.push_back(static_cast<TypePiece>(i));
        pieces.insert(pieces.end(), static_cast<size_t>(barresEnPlus), TypePiece::I);
        std::ranges::shuffle(pieces, rng);
    }
    TypePiece type = pieces.back();
    pieces.pop_back();
    return type;
}
