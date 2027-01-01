// The list of shops and the way they are assigned come from Fortune Avenue's
// fortunestreetdata.cpp and autoassignshopmodelsdialog.cpp (GPL-3.0),
// https://github.com/FortuneStreetModding/fortune-avenue-qt at b866276.
#include "boardfile/shops.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <random>

namespace boardfile {
namespace {

using Row = std::vector<double>;

// Gives every row its own column at the lowest total cost, by the Hungarian
// method. There must be at least as many columns as rows.
std::vector<int> assignColumns(const std::vector<Row>& cost) {
    const std::size_t rows = cost.size();
    const std::size_t columns = rows ? cost[0].size() : 0;
    // Row and column 0 are helpers, so real ones count from 1.
    std::vector<double> rowPrice(rows + 1), columnPrice(columns + 1);
    std::vector<std::size_t> rowOf(columns + 1), previous(columns + 1);
    for (std::size_t r = 1; r <= rows; ++r) {
        rowOf[0] = r;
        std::size_t c = 0;
        Row least(columns + 1, std::numeric_limits<double>::infinity());
        std::vector<char> done(columns + 1);
        do {
            done[c] = 1;
            const std::size_t row = rowOf[c];
            double step = std::numeric_limits<double>::infinity();
            std::size_t next = 0;
            for (std::size_t k = 1; k <= columns; ++k) {
                if (done[k]) continue;
                const double slack = cost[row - 1][k - 1] - rowPrice[row] - columnPrice[k];
                if (slack < least[k]) {
                    least[k] = slack;
                    previous[k] = c;
                }
                if (least[k] < step) {
                    step = least[k];
                    next = k;
                }
            }
            for (std::size_t k = 0; k <= columns; ++k) {
                if (done[k]) {
                    rowPrice[rowOf[k]] += step;
                    columnPrice[k] -= step;
                } else {
                    least[k] -= step;
                }
            }
            c = next;
        } while (rowOf[c] != 0);
        while (c) {
            rowOf[c] = rowOf[previous[c]];
            c = previous[c];
        }
    }
    std::vector<int> result(rows, -1);
    for (std::size_t k = 1; k <= columns; ++k) {
        if (rowOf[k]) result[rowOf[k] - 1] = static_cast<int>(k - 1);
    }
    return result;
}

} // namespace

const std::vector<ShopModel>& shopModels() {
    static const std::vector<ShopModel> models = {
        {5, "Scrap-paper shop"},
        {6, "Wool shop"},
        {7, "Bottle store"},
        {8, "Secondhand book shop"},
        {9, "Scrap-metal supplier"},
        {10, "Stationery shop"},
        {11, "General store"},
        {12, "Florist's"},
        {13, "Ice-cream shop"},
        {14, "Comic-book shop"},
        {15, "Dairy"},
        {16, "Doughnut shop"},
        {17, "Pizza shack"},
        {18, "Bakery"},
        {19, "Grocery store"},
        {20, "Pharmacy"},
        {21, "Fish market"},
        {22, "Toy shop"},
        {23, "Bookshop"},
        {24, "Cosmetics boutique"},
        {25, "T-shirt shop"},
        {26, "Fruit stall"},
        {27, "Photography studio"},
        {28, "Coffee shop"},
        {29, "Butcher shop"},
        {30, "Restaurant"},
        {31, "Barbershop"},
        {32, "Hat boutique"},
        {33, "Hardware store"},
        {34, "Gift shop"},
        {35, "Launderette"},
        {36, "Shoe shop"},
        {37, "Clothing store"},
        {38, "Optician's"},
        {39, "Clockmaker's"},
        {40, "Furniture shop"},
        {41, "Sports shop"},
        {42, "Locksmith's"},
        {43, "Glassmaker's"},
        {44, "Sushi restaurant"},
        {45, "Art gallery"},
        {46, "Leatherware boutique"},
        {47, "Pet shop"},
        {48, "Nail salon"},
        {49, "Spice shop"},
        {50, "Music shop"},
        {51, "Surf shop"},
        {52, "Boating shop"},
        {53, "Cartographer's"},
        {54, "Alloy rims shop"},
        {55, "Fashion boutique"},
        {56, "Waxworks"},
        {57, "Lens shop"},
        {58, "Kaleidoscope shop"},
        {59, "Crystal ball shop"},
        {61, "Gemstone supplier"},
        {62, "Taxidermy studio"},
        {65, "Antiques dealer's"},
        {68, "Goldsmith's"},
        {70, "Fossil shop"},
        {72, "Music-box shop"},
        {75, "Marionette workshop"},
        {76, "Health shop"},
        {80, "Organic food shop"},
        {81, "Bridal boutique"},
        {85, "Autograph shop"},
        {90, "Meteorite shop"},
        {98, "Department store"},
    };
    return models;
}

const ShopModel* findShopModel(int id) {
    for (const ShopModel& m : shopModels()) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

std::vector<int> assignShopModels(Board& board, const ShopOptions& options) {
    std::vector<int> shops;
    std::vector<int> taken;
    for (std::size_t i = 0; i < board.squares.size(); ++i) {
        const Square& s = board.squares[i];
        if (s.type != SquareType::Property) continue;
        if (options.onlyUnset && s.shopModel != 0) {
            taken.push_back(s.shopModel);
        } else {
            shops.push_back(static_cast<int>(i));
        }
    }
    // More shops than kinds: use each kind as often as needed, but no more.
    const auto& models = shopModels();
    std::vector<const ShopModel*> choices;
    std::vector<int> timesUsed; // before this choice
    for (int round = 0; choices.size() < shops.size() || round == 0; ++round) {
        for (const ShopModel& m : models) {
            const bool free = std::find(taken.begin(), taken.end(), m.id) == taken.end();
            if (options.unique && round == 0 && !free) continue;
            choices.push_back(&m);
            timesUsed.push_back(round);
        }
    }

    std::mt19937 random(options.seed);
    std::vector<Row> cost;
    for (int i : shops) {
        Row row;
        for (const ShopModel* m : choices) {
            row.push_back(options.pick == ShopPick::Random
                              ? static_cast<double>(random() % 1000)
                              : std::abs(board.squares[i].value - m->value()));
        }
        cost.push_back(std::move(row));
    }
    std::vector<int> chosen;
    if (options.unique) {
        // Going round again must cost more than any first use.
        for (Row& row : cost) {
            for (std::size_t c = 0; c < row.size(); ++c) row[c] += 1e6 * timesUsed[c];
        }
        chosen = assignColumns(cost);
    } else {
        for (const Row& row : cost)
            chosen.push_back(static_cast<int>(std::min_element(row.begin(), row.end()) - row.begin()));
    }

    std::vector<int> changed;
    for (std::size_t n = 0; n < shops.size(); ++n) {
        Square& s = board.squares[shops[n]];
        const auto model = static_cast<std::uint8_t>(choices[chosen[n]]->id);
        if (s.shopModel == model) continue;
        s.shopModel = model;
        changed.push_back(shops[n]);
    }
    return changed;
}

} // namespace boardfile
