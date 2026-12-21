#include "test_framework.hpp"

#include "app/pets_view.hpp"
#include "app/shop_reader.hpp"
#include "game/pet_names.hpp"
#include "pets/pet_plugin.hpp"
#include "pets/pet_store.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace aion2;
using namespace aion2::pets;

namespace {

constexpr Micros kStart = 1'792'152'000'000'000ULL;
constexpr uint32_t kStatue = 1167;
constexpr uint32_t kCrasaur = 1022;

[[nodiscard]] Micros at(double seconds) { return kStart + from_seconds(seconds); }

proto::ParsedEvent own(const char* name, double seconds) {
    proto::Identity i;
    i.id = 7;
    i.name = name;
    i.own = true;
    proto::ParsedEvent e;
    e.ts = at(seconds);
    e.event = i;
    return e;
}

proto::ParsedEvent list(uint32_t level, uint32_t points, double seconds) {
    proto::PetList l;
    l.pets.push_back({kStatue, level, points});
    proto::ParsedEvent e;
    e.ts = at(seconds);
    e.event = l;
    return e;
}

proto::ParsedEvent souls(uint32_t pet_id, uint32_t amount, double seconds) {
    proto::ParsedEvent e;
    e.ts = at(seconds);
    e.event = proto::PetSouls{pet_id, amount};
    return e;
}

/// A line of text as the recognition gives it: words of 10 pixels a letter.
app::TextLine line(std::initializer_list<const char*> words, float x, float y) {
    app::TextLine out;
    for (const char* word : words) {
        const float w = 10.0f * static_cast<float>(std::string(word).size());
        out.push_back({word, {x, y, w, 20.0f}});
        x += w + 8.0f;
    }
    return out;
}

} // namespace

TEST_CASE(Pets, SoulsLevelAPetUpAsTheGameDoes) {
    PetProgress p;
    TEST_ASSERT_EQ(p.to_max(), 105u);
    p.add(4);
    TEST_ASSERT_EQ(p.level, 0u);
    p.add(1);
    TEST_ASSERT_EQ(p.level, 1u);
    TEST_ASSERT_EQ(p.souls, 0u);
    // Over two levels at once, what is left carried on.
    p = {};
    p.add(40);
    TEST_ASSERT_EQ(p.level, 2u);
    TEST_ASSERT_EQ(p.souls, 10u);
    TEST_ASSERT_EQ(p.to_max(), 65u);
    p.add(500);
    TEST_ASSERT(p.maxed());
    TEST_ASSERT_EQ(p.souls, 0u);
    TEST_ASSERT_EQ(p.to_max(), 0u);
}

TEST_CASE(Pets, EachCharacterKeepsTheirOwn) {
    PetPlugin plugin;
    plugin.on_event(own("Ariel", 0.0));
    TEST_ASSERT_FALSE(plugin.snapshot().known);
    plugin.on_event(list(2, 67, 1.0));
    plugin.on_event(souls(kStatue, 3, 5.0));
    PetSnapshot s = plugin.snapshot();
    TEST_ASSERT(s.known);
    TEST_ASSERT_EQ(progress_of(s.book, kStatue).souls, 70u);
    TEST_ASSERT_EQ(s.souls_gained, uint64_t{3});
    TEST_ASSERT_FALSE(s.gains[0].level_up);
    plugin.on_event(souls(kStatue, 5, 6.0));
    TEST_ASSERT(plugin.snapshot().gains[0].level_up);
    TEST_ASSERT(progress_of(plugin.snapshot().book, kStatue).maxed());

    // Another character, their list ahead of their record.
    plugin.on_event(list(0, 2, 100.0));
    plugin.on_event(own("Zikel", 101.0));
    s = plugin.snapshot();
    TEST_ASSERT_EQ(s.character, std::string("Zikel"));
    TEST_ASSERT_EQ(progress_of(s.book, kStatue).souls, 2u);
    TEST_ASSERT(s.gains.empty());
    TEST_ASSERT_EQ(plugin.library().size(), size_t{2});
    TEST_ASSERT(progress_of(plugin.library().at("Ariel"), kStatue).maxed());
}

TEST_CASE(Pets, TheSavedLibraryComesBack) {
    PetLibrary library;
    library["Ariel"][kStatue] = {2, 67};
    library["Ariel"][kCrasaur] = {3, 0};
    TEST_ASSERT(library_from(to_json(library)) == library);

    PetPlugin plugin;
    plugin.load(library);
    plugin.on_event(own("Ariel", 0.0));
    const PetSnapshot s = plugin.snapshot();
    TEST_ASSERT(s.known);
    TEST_ASSERT_FALSE(s.current);
    TEST_ASSERT_EQ(progress_of(s.book, kStatue).souls, 67u);
}

TEST_CASE(Pets, OpenedInTheWorldItStartsFromTheLastCharacter) {
    PetLibrary library;
    library["Ariel"][kStatue] = {2, 15};
    PetPlugin plugin;
    plugin.load(library);  // a file from before the name was saved
    TEST_ASSERT(plugin.snapshot().known);
    TEST_ASSERT_FALSE(plugin.snapshot().current);
    plugin.on_event(souls(kStatue, 5, 1.0));
    TEST_ASSERT_EQ(progress_of(plugin.library().at("Ariel"), kStatue).souls, 20u);

    // Then another enters: the list is theirs, not the one's assumed.
    plugin.on_event(list(0, 2, 5.0));
    plugin.on_event(own("Zikel", 6.0));
    TEST_ASSERT_EQ(progress_of(plugin.library().at("Ariel"), kStatue).souls, 20u);
    TEST_ASSERT_EQ(progress_of(plugin.library().at("Zikel"), kStatue).souls, 2u);

    // Of two, the one last played.
    const config::JsonValue json = to_json(plugin.library(), plugin.last_character());
    PetPlugin next;
    next.load(library_from(json), last_character_from(json));
    TEST_ASSERT_EQ(next.snapshot().character, std::string("Zikel"));
    PetPlugin unsure;
    unsure.load(library_from(json));
    TEST_ASSERT_FALSE(unsure.snapshot().known);
}

TEST_CASE(Pets, NamesAreComparedWithoutAccentsOrCase) {
    TEST_ASSERT_EQ(game::fold_name("  Manduri luchador \xC3\xA9lite "), std::string("manduri luchador elite"));
    TEST_ASSERT_EQ(game::pet_label(kCrasaur), std::string("Crasaur"));
    TEST_ASSERT_EQ(game::pet_label(9999), std::string("Pet #9999"));
}

TEST_CASE(Pets, TheOverlayShowsEachPetOnceLatestFirst) {
    PetSnapshot s;
    s.known = true;
    s.book[kStatue] = {2, 70};
    s.book[kCrasaur] = {1, 3};
    s.gains = {{at(3), kStatue, 2, {2, 70}, false}, {at(2), kCrasaur, 1, {1, 3}, false}, {at(1), kStatue, 1, {2, 68}, false}};
    app::PetSettings settings;
    const app::PetLayout layout = app::pet_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), size_t{2});
    TEST_ASSERT_EQ(layout.rows[0].pet_id, kStatue);
    TEST_ASSERT_EQ(layout.rows[0].progress.souls, 70u);
    TEST_ASSERT_EQ(layout.rows[1].pet_id, kCrasaur);
}

TEST_CASE(Pets, TheShopCountSaysWhatIsHeldAndWhatIsLeft) {
    TEST_ASSERT_EQ(app::shop_count_text({2, 67}), std::string("Lv 2  67/75  8 to MAX"));
    TEST_ASSERT_EQ(app::shop_count_text({0, 0}), std::string("Lv 0  0/5  105 to MAX"));
    TEST_ASSERT_EQ(app::shop_count_text({3, 0}), std::string("MAX"));
}

TEST_CASE(ShopReader, FindsTheRowsInBothLanguages) {
    const std::vector<app::TextLine> english{line({"Flame", "Stone", "Guardian", "Statue", "Soul"}, 90, 20),
                                             line({"12,500"}, 620, 20), line({"Crasaur", "Soul"}, 90, 60)};
    auto rows = app::find_shop_rows(english);
    TEST_ASSERT_EQ(rows.size(), size_t{2});
    TEST_ASSERT_EQ(rows[0].pet_id, kStatue);
    TEST_ASSERT_NEAR(rows[0].rect.x, 90.0f, 0.1f);
    TEST_ASSERT_EQ(rows[1].pet_id, kCrasaur);

    const std::vector<app::TextLine> spanish{
        line({"Alma", "de", "Estatua", "guardiana", "de", "piedra", "de", "llamas"}, 90, 20)};
    rows = app::find_shop_rows(spanish);
    TEST_ASSERT_EQ(rows.size(), size_t{1});
    TEST_ASSERT_EQ(rows[0].pet_id, kStatue);
}

TEST_CASE(ShopReader, ReadsTheCardsOfTheGamesShop) {
    // As Windows read the game's own shop, 2560 x 720 enlarged 1.5 times.
    const std::vector<app::TextLine> lines{
        {{"Pet:", {1270, 298, 31, 14}}, {"Klaw", {1307, 298, 39, 14}}},
        {{"Pet:", {1282, 606, 31, 14}}, {"Unstable", {1319, 605, 72, 15}}},
        {{"Pet:", {1724, 375, 31, 14}}, {"Baby", {1761, 374, 41, 17}}, {"Odyte.\xE2\x80\x9E", {1806, 375, 59, 17}}},
        {{"Pets", {1900, 73, 40, 13}}},
        {{"Pet:", {1502, 354, 31, 14}}, {"Sparkie", {1540, 353, 61, 17}}},
        {{"Pet:", {1526, 649, 31, 14}}, {"Ashen", {1563, 649, 50, 14}}, {"Lupy.\xE2\x80\x9E", {1619, 650, 51, 16}}},
        {{"Pet:", {1995, 375, 32, 14}}, {"Swarm", {2033, 375, 56, 14}}},
        {{"Pet:", {2238, 354, 32, 14}}, {"Harcon", {2276, 354, 58, 14}}},
        {{"Pet:", {2167, 649, 31, 14}}, {"Drana", {2204, 649, 49, 14}}, {"Muta...", {2260, 649, 54, 14}}},
        {{"Pet:", {2458, 298, 31, 14}}, {"Red", {2495, 298, 31, 14}}},
        {{"Pet:", {2414, 606, 31, 14}}, {"Ashen", {2451, 606, 50, 14}}, {"Agrint", {2507, 606, 49, 17}}},
    };
    const auto rows = app::find_shop_rows(lines);
    std::vector<uint32_t> ids;
    for (const app::ShopMatch& row : rows) {
        TEST_ASSERT(row.card);
        ids.push_back(row.pet_id);
    }
    // "Red", half covered, may be several pets: it gets no count.
    TEST_ASSERT_EQ(rows.size(), size_t{9});
    TEST_ASSERT((std::vector<uint32_t>{ids[0], ids[1], ids[2], ids[3], ids[4], ids[5], ids[6], ids[8]} ==
                 std::vector<uint32_t>{1005, 1117, 1008, 1006, 1132, 1013, 1077, 1208}));
    // "Drana Muta..." is Drana Mutant Brute or Drana Mutant, and only it is in doubt.
    TEST_ASSERT_EQ(std::min(rows[7].pet_id, rows[7].or_pet_id), 1153u);
    TEST_ASSERT_EQ(std::max(rows[7].pet_id, rows[7].or_pet_id), 1179u);
    TEST_ASSERT_EQ(std::count_if(rows.begin(), rows.end(), [](const auto& r) { return r.or_pet_id != 0; }), 1);
    TEST_ASSERT_NEAR(rows[0].rect.w, 76.0f, 0.1f);
}

TEST_CASE(ShopReader, AThinLetterTellsWhichPetACutNameIs) {
    // "Ultimate Wi..." is how the game cuts the Wind one, so this is the Water one.
    const auto water = app::find_shop_rows(std::vector<app::TextLine>{line({"Pet:", "Ultimate", "W..."}, 20, 90)});
    TEST_ASSERT_EQ(water.size(), size_t{1});
    TEST_ASSERT_EQ(water[0].pet_id, 1090u);
    TEST_ASSERT_EQ(water[0].or_pet_id, 0u);
    const auto wind = app::find_shop_rows(std::vector<app::TextLine>{line({"Pet:", "Ultimate", "Wi..."}, 20, 90)});
    TEST_ASSERT_EQ(wind[0].pet_id, 1079u);
    TEST_ASSERT_EQ(wind[0].or_pet_id, 0u);
}

TEST_CASE(ShopReader, JoinsATitleSplitByTheEdgeOfAWindow) {
    const std::vector<app::TextLine> lines{{{"ng", {1690, 201, 13, 9}}, {"Slink", {1707, 199, 25, 9}}},
                                           {{"pet", {1643, 199, 18, 10}}},
                                           {{":", {1662, 201, 2, 6}}, {"Yo", {1668, 199, 14, 9}}}};
    const auto rows = app::find_shop_rows(lines);
    TEST_ASSERT_EQ(rows.size(), size_t{1});
    TEST_ASSERT_EQ(rows[0].pet_id, 1121u);
}

TEST_CASE(ShopReader, ACardNeedsATitle) {
    TEST_ASSERT(app::find_shop_rows(std::vector<app::TextLine>{line({"Pet:"}, 20, 90)}).empty());
    TEST_ASSERT(app::find_shop_rows(std::vector<app::TextLine>{line({"Pets", "show", "here"}, 20, 90)}).empty());
    TEST_ASSERT(app::find_shop_rows(std::vector<app::TextLine>{line({"Obtained", "Pet:", "Klaw"}, 20, 90)}).empty());
    const auto joined = app::find_shop_rows(std::vector<app::TextLine>{line({"Pet:Klaw"}, 20, 90)});
    TEST_ASSERT_EQ(joined.size(), size_t{1});
    TEST_ASSERT_EQ(joined[0].pet_id, 1005u);
}

TEST_CASE(ShopReader, ACardsCountSaysBothPetsWhenTheNameMayBeEither) {
    pets::PetBook book;
    book[1153] = {2, 57};
    book[1005] = {3, 0};
    TEST_ASSERT_EQ(app::card_count_text({1153, {}, 0, true}, book), std::string("57/75  18 left"));
    TEST_ASSERT_EQ(app::card_count_text({1005, {}, 0, true}, book), std::string("MAX"));
    TEST_ASSERT_EQ(app::card_count_text({1153, {}, 1179, true}, book), std::string("57/75 or 0/5"));
}

TEST_CASE(ShopReader, LetsOneWrongLetterThroughInALongName) {
    const std::vector<app::TextLine> lines{line({"F1ame", "Stone", "Guardian", "Statue", "Soul"}, 90, 20)};
    const auto rows = app::find_shop_rows(lines);
    TEST_ASSERT_EQ(rows.size(), size_t{1});
    TEST_ASSERT_EQ(rows[0].pet_id, kStatue);
}

TEST_CASE(ShopReader, LeavesMonstersAndLootAlone) {
    // A monster's name over its head, and the chat telling of a soul.
    TEST_ASSERT(app::find_shop_rows(std::vector<app::TextLine>{line({"Crasaur"}, 400, 300)}).empty());
    TEST_ASSERT(
        app::find_shop_rows(std::vector<app::TextLine>{line({"Obtained", "Crasaur", "Soul"}, 20, 900)}).empty());
    TEST_ASSERT(app::find_shop_rows(std::vector<app::TextLine>{line({"Soul", "Shop"}, 20, 900)}).empty());
}

TEST_CASE(ShopReader, KeepsACardTheNextReadingMissesWhileThePageStands) {
    const app::ShopMatch a{1005, {846, 199, 51, 9}, 0, true};
    const app::ShopMatch b{1006, {1001, 236, 66, 11}, 0, true};
    const app::ShopMatch c{1008, {1149, 250, 94, 11}, 0, true};
    TEST_ASSERT_EQ(app::keep_unread_cards({a, b, c}, {a, b}).size(), size_t{3});
    // Another page: one card in a place of before is not enough.
    const app::ShopMatch other{1013, {1001, 236, 66, 11}, 0, true};
    TEST_ASSERT_EQ(app::keep_unread_cards({a, b, c}, {a, other}).size(), size_t{2});
    // One card read again of three is enough while nothing contradicts it.
    TEST_ASSERT_EQ(app::keep_unread_cards({a, b, c}, {c}).size(), size_t{3});
}

TEST_CASE(ShopReader, AReadingWithNoCardKeepsThemOnceOnly) {
    const app::ShopMatch a{1005, {846, 199, 51, 9}, 0, true};
    const app::ShopMatch b{1006, {1001, 236, 66, 11}, 0, true};
    const auto once = app::keep_unread_cards({a, b}, {});
    TEST_ASSERT_EQ(once.size(), size_t{2});
    TEST_ASSERT(app::keep_unread_cards(once, {}).empty());
    // Read again, the count of missed readings starts over.
    TEST_ASSERT_EQ(app::keep_unread_cards(once, {a, b})[0].unread, uint16_t{0});
}

TEST_CASE(ShopReader, ACardUnreadForLongGoes) {
    const app::ShopMatch a{1005, {846, 199, 51, 9}, 0, true};
    const app::ShopMatch b{1006, {1001, 236, 66, 11}, 0, true};
    std::vector<app::ShopMatch> rows{a, b};
    for (int i = 0; i < 20; ++i) rows = app::keep_unread_cards(rows, {a});
    TEST_ASSERT_EQ(rows.size(), size_t{1});
}

TEST_CASE(ShopReader, FindsTheDialogToBuyAPet) {
    // The cards, and over them a dialog: its title, the pet, a quantity and two buttons.
    const std::vector<app::TextLine> lines{
        line({"Pet:", "Klaw"}, 100, 100),        line({"Pet:", "Sparkie"}, 400, 100),
        line({"Pet:", "Swarm"}, 320, 380),       line({"Purchase"}, 300, 250),
        line({"Pet:", "Harcon"}, 300, 300),      line({"Quantity", "1"}, 300, 340),
        line({"Cancel"}, 300, 420),              line({"Buy"}, 420, 420),
        line({"Player:", "anyone", "buy", "souls?"}, 20, 900),
    };
    const app::TextRect dialog = app::find_shop_dialog(lines);
    TEST_ASSERT_NEAR(dialog.x, 280.0f, 0.1f);
    TEST_ASSERT_NEAR(dialog.y, 230.0f, 0.1f);
    TEST_ASSERT_NEAR(dialog.bottom(), 460.0f, 0.1f);
    // Only the cards clear of it keep their counts: Klaw and Sparkie.
    const auto rows = app::clear_of(app::find_shop_rows(lines), dialog);
    TEST_ASSERT_EQ(rows.size(), size_t{2});
    for (const auto& row : rows) TEST_ASSERT(row.pet_id == 1005u || row.pet_id == 1006u);
}

TEST_CASE(ShopReader, AButtonOnEachCardIsNoDialog) {
    const std::vector<app::TextLine> lines{
        line({"Pet:", "Klaw"}, 100, 100), line({"Buy"}, 100, 160),
        line({"Pet:", "Swarm"}, 300, 100), line({"Buy"}, 300, 160),
        line({"Pet:", "Sparkie"}, 500, 100), line({"Buy"}, 500, 160),
    };
    TEST_ASSERT(app::find_shop_dialog(lines).w == 0.0f);
    TEST_ASSERT_EQ(app::clear_of(app::find_shop_rows(lines), app::find_shop_dialog(lines)).size(), size_t{3});
}

TEST_CASE(ShopReader, WordsOfALevelledPictureGoBackToTheirPlace) {
    // Read on a picture 2560x1600 by Windows' recognition: the card at 560,182 came at 486,274.
    std::vector<app::TextLine> lines{line({"Klaw"}, 0, 0)};
    app::TextRect& r = lines[0][0].rect;
    r = {486.0f - 40.0f, 274.0f - 10.0f, 80.0f, 20.0f};
    app::turn_back(lines, 6.75f, 2560.0f, 1600.0f);
    TEST_ASSERT(std::fabs(r.x + 40.0f - 560.0f) < 8.0f);
    TEST_ASSERT(std::fabs(r.y + 10.0f - 182.0f) < 8.0f);
    TEST_ASSERT(r.w == 80.0f && r.h == 20.0f);
}

TEST_CASE(ShopReader, TheGamesNoticesAreNoDialog) {
    // Each purchase shows one, wherever it falls; the shop has its purchase log's button.
    for (const auto& notice : {line({"Compra", "completada."}, 100, 160), line({"Compra", "no", "disponible"}, 100, 160),
                               line({"Purchase", "complete."}, 100, 160), line({"Registrar", "compra"}, 100, 160)}) {
        const std::vector<app::TextLine> lines{line({"Mascota:", "Klaw"}, 100, 100), notice};
        TEST_ASSERT(app::find_shop_dialog(lines).w == 0.0f);
    }
}

TEST_CASE(ShopReader, WordsFarApartAreNotOneDialog) {
    // A key's prompt at the bottom and a word at the top: joined, they would cross the page.
    const std::vector<app::TextLine> lines{line({"F", "Cancelar"}, 1200, 1300), line({"Comprar"}, 60, 40)};
    TEST_ASSERT(app::find_shop_dialog(lines).h < 100.0f);
}

namespace {

const std::vector<app::ShopMatch> kPage{{1005, {100, 100, 76, 14}, 0, true},
                                        {1006, {400, 100, 90, 14}, 0, true},
                                        {1008, {700, 100, 94, 14}, 0, true}};
constexpr app::TextRect kOverAll{50, 50, 900, 300};
constexpr app::TextRect kOverOne{380, 90, 120, 200};

} // namespace

TEST_CASE(ShopPage, TheCardsUnderADialogComeBackAsItCloses) {
    app::ShopPage page;
    TEST_ASSERT_EQ(page.read(kPage, {}).size(), size_t{3});
    // It covers them all for a while, its own line naming the pet.
    const app::ShopMatch named{1013, {300, 200, 80, 14}, 0, true};
    for (int i = 0; i < 20; ++i) {
        TEST_ASSERT(page.read({named}, kOverAll).empty());
        TEST_ASSERT(page.dialog_open());
    }
    // Gone, and only one of the three is read at first: all three are back.
    TEST_ASSERT_EQ(page.read({kPage[1]}, {}).size(), size_t{3});
    TEST_ASSERT(!page.dialog_open());
}

TEST_CASE(ShopPage, OnlyTheCardsUnderTheDialogStepAside) {
    app::ShopPage page;
    (void)page.read(kPage, {});
    TEST_ASSERT_EQ(page.read({kPage[0], kPage[2]}, kOverOne).size(), size_t{2});
    TEST_ASSERT_EQ(page.read(kPage, {}).size(), size_t{3});
}

TEST_CASE(ShopPage, ADialogsWordsMissedOnceDoNotCloseIt) {
    app::ShopPage page;
    (void)page.read(kPage, {});
    (void)page.read({kPage[0], kPage[2]}, kOverOne);
    TEST_ASSERT_EQ(page.read({kPage[0], kPage[2]}, {}).size(), size_t{2});
    TEST_ASSERT(page.dialog_open());
    // Missed again and again, it is closed.
    (void)page.read({kPage[0], kPage[2]}, {});
    TEST_ASSERT_EQ(page.read({kPage[0], kPage[2]}, {}).size(), size_t{3});
    TEST_ASSERT(!page.dialog_open());
}

TEST_CASE(ShopPage, AnotherPageUnderADialogIsNotTheOldOne) {
    app::ShopPage page;
    (void)page.read(kPage, {});
    (void)page.read({}, kOverAll);
    const app::ShopMatch other{1013, {100, 100, 76, 14}, 0, true};
    std::vector<app::ShopMatch> rows;
    for (int i = 0; i < 4; ++i) rows = page.read({other}, {});
    TEST_ASSERT_EQ(rows.size(), size_t{1});
    TEST_ASSERT_EQ(rows[0].pet_id, 1013u);
}

TEST_CASE(ShopPage, TheShopClosedWithItsDialogLeavesNothing) {
    app::ShopPage page;
    (void)page.read(kPage, {});
    (void)page.read({}, kOverAll);
    for (int i = 0; i < 5; ++i) TEST_ASSERT(page.read({}, {}).empty());
    TEST_ASSERT(!page.dialog_open());
    // Nor does a word of another window hold the page for ever.
    (void)page.read(kPage, {});
    for (int i = 0; i < 200; ++i) (void)page.read({}, kOverAll);
    TEST_ASSERT(!page.dialog_open());
}

TEST_CASE(ShopPage, ADialogOverNoCardIsNone) {
    app::ShopPage page;
    TEST_ASSERT(page.read({}, kOverAll).empty());
    TEST_ASSERT(!page.dialog_open());
    (void)page.read(kPage, {});
    TEST_ASSERT_EQ(page.read(kPage, {1500, 900, 80, 30}).size(), size_t{3});
    TEST_ASSERT(!page.dialog_open());
}

TEST_CASE(ShopReader, DropsACardTwoReadingsDisagreeOn) {
    const app::ShopMatch a{1005, {846, 199, 51, 9}, 0, true};
    const app::ShopMatch b{1006, {1001, 236, 66, 11}, 0, true};
    const app::ShopMatch c{1008, {1149, 250, 94, 11}, 0, true};
    const app::ShopMatch other{1013, {1001, 236, 66, 11}, 0, true};
    const auto rows = app::keep_unread_cards({a, b, c}, {a, other, c});
    TEST_ASSERT_EQ(rows.size(), size_t{2});
    TEST_ASSERT_EQ(rows[0].pet_id, 1005u);
    TEST_ASSERT_EQ(rows[1].pet_id, 1008u);
    // The same pet, read now as one of the two it may be, is no disagreement.
    const app::ShopMatch either{1006, {1001, 236, 66, 11}, 1013, true};
    TEST_ASSERT_EQ(app::keep_unread_cards({a, either, c}, {a, other, c}).size(), size_t{3});
}
