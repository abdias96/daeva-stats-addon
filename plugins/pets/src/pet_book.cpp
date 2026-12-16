#include "pets/pet_book.hpp"

#include <algorithm>

namespace aion2::pets {

uint32_t PetProgress::total() const noexcept {
    if (maxed()) return kSoulsToMax;
    uint32_t sum = souls;
    for (uint32_t l = 0; l < level; ++l) sum += kLevelCost[l];
    return std::min(sum, kSoulsToMax);
}

void PetProgress::add(uint32_t amount) noexcept {
    souls += amount;
    while (!maxed() && souls >= kLevelCost[level]) {
        souls -= kLevelCost[level];
        ++level;
    }
    if (maxed()) souls = 0;
}

PetBook book_from(const proto::PetList& list) {
    PetBook book;
    for (const proto::PetList::Pet& pet : list.pets) {
        PetProgress p{std::min(pet.level, kMaxLevel), pet.points};
        if (p.maxed()) p.souls = 0;
        if (p != PetProgress{}) book[pet.id] = p;
    }
    return book;
}

PetProgress progress_of(const PetBook& book, uint32_t id) noexcept {
    const auto it = book.find(id);
    return it != book.end() ? it->second : PetProgress{};
}

} // namespace aion2::pets
